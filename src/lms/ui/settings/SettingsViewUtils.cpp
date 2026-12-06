/*
 * Copyright (C) 2018 Emeric Poupon
 *
 * This file is part of LMS.
 *
 * LMS is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LMS is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with LMS.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "SettingsViewUtils.hpp"

#include <cassert>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <Wt/WButtonGroup.h>
#include <Wt/WDateEdit.h>
#include <Wt/WLocalDateTime.h>
#include <Wt/WPushButton.h>
#include <Wt/WRadioButton.h>
#include <Wt/WString.h>
#include <Wt/WTemplate.h>
#include <Wt/WText.h>
#include <Wt/WTime.h>

#include "database/ISession.hpp"
#include "database/objects/Listen.hpp"
#include "database/objects/ListenBackendSync.hpp"
#include "database/objects/TrackFeedbackBackendSync.hpp"
#include "database/objects/User.hpp"

#include "LmsApplication.hpp"
#include "ModalManager.hpp"

namespace lms::ui::utils
{
    namespace
    {
        // the user picks a day in their own time zone, but listens are stored in UTC
        Wt::WDateTime toUTCStartOfDay(const Wt::WDate& date, const Wt::WLocale& locale)
        {
            if (!locale.timeZone())
                return Wt::WDateTime{ date };

            // a DST change can skip or repeat midnight: without a choice, Wt makes such a time invalid, which would mean no lower bound
            Wt::WLocalDateTime startOfDay{ locale };
            startOfDay.setDateTime(date, Wt::WTime{ 0, 0 }, false /* earliest */);
            return startOfDay.toUTC();
        }

        Wt::WString getListenCountText(const Wt::WDateTime& since)
        {
            std::size_t count{};
            {
                auto transaction{ LmsApp->getDbSession().createReadTransaction() };
                count = db::Listen::getCount(LmsApp->getDbSession(), db::Listen::FindParameters{}.setUser(LmsApp->getUserId()).setMinDateTime(since));
            }

            return Wt::WString::trn("Lms.Settings.listens-count", count).arg(count);
        }

        // Workaround to make the button group outlive the radio buttons in the template as WButtonGroup::removeButton still reads the group after the removed button released it
        class ListensModalTemplate final : public Wt::WTemplate
        {
        public:
            using Wt::WTemplate::WTemplate;

            ~ListensModalTemplate() override
            {
                clear();
            }
            ListensModalTemplate(const ListensModalTemplate&) = delete;
            ListensModalTemplate& operator=(const ListensModalTemplate&) = delete;

            Wt::WButtonGroup& getButtonGroup() { return *_buttonGroup; }

        private:
            const std::shared_ptr<Wt::WButtonGroup> _buttonGroup{ std::make_shared<Wt::WButtonGroup>() };
        };

        Wt::WString toLocalDateString(const Wt::WDateTime& dateTime)
        {
            const Wt::WLocale& locale{ LmsApp->locale() };
            if (!locale.timeZone())
                return dateTime.date().toString(locale.dateFormat());

            return dateTime.toLocalTime(locale).date().toString(locale.dateFormat());
        }

        Wt::WString toLocalTimeString(const Wt::WDateTime& dateTime)
        {
            const Wt::WLocale& locale{ LmsApp->locale() };
            if (!locale.timeZone())
                return dateTime.time().toString(locale.timeFormat()) + " (UTC)";

            return dateTime.toLocalTime(locale).time().toString(locale.timeFormat());
        }

        void bindDetail(Wt::WTemplate& t, const std::optional<Wt::WString>& detail)
        {
            t.setCondition("if-detail", detail.has_value());
            if (detail)
                t.bindString("detail", *detail, Wt::TextFormat::Plain);
        }

        Wt::WString getFailureText(const scrobbling::SyncStatus::Failure& failure)
        {
            Wt::WString res;
            switch (failure.reason)
            {
            case scrobbling::SyncStatus::Failure::Reason::ServerUnreachable:
                res = Wt::WString::tr("Lms.Settings.sync-failure-server-unreachable");
                break;
            case scrobbling::SyncStatus::Failure::Reason::AccessRefused:
                res = Wt::WString::tr("Lms.Settings.sync-failure-access-refused");
                break;
            case scrobbling::SyncStatus::Failure::Reason::ServerError:
                assert(failure.httpStatus);
                res = Wt::WString::tr("Lms.Settings.sync-failure-server-error").arg(*failure.httpStatus);
                break;
            case scrobbling::SyncStatus::Failure::Reason::UnexpectedReply:
                res = Wt::WString::tr("Lms.Settings.sync-failure-unexpected-reply");
                break;
            case scrobbling::SyncStatus::Failure::Reason::DailyLimitReached:
                res = Wt::WString::tr("Lms.Settings.sync-failure-daily-limit-reached");
                break;
            }

            return res;
        }

        Wt::WString getFailureText(const feedback::SyncStatus::Failure& failure)
        {
            Wt::WString res;
            switch (failure.reason)
            {
            case feedback::SyncStatus::Failure::Reason::ServerUnreachable:
                res = Wt::WString::tr("Lms.Settings.sync-failure-server-unreachable");
                break;
            case feedback::SyncStatus::Failure::Reason::AccessRefused:
                res = Wt::WString::tr("Lms.Settings.sync-failure-access-refused");
                break;
            case feedback::SyncStatus::Failure::Reason::ServerError:
                assert(failure.httpStatus);
                res = Wt::WString::tr("Lms.Settings.sync-failure-server-error").arg(*failure.httpStatus);
                break;
            case feedback::SyncStatus::Failure::Reason::UnexpectedReply:
                res = Wt::WString::tr("Lms.Settings.sync-failure-unexpected-reply");
                break;
            }

            return res;
        }

        // Retry is scrobbling::SyncStatus::Retry or feedback::SyncStatus::Retry
        template<typename Retry>
        void bindSyncState(Wt::WTemplate& section, const std::optional<Retry>& retry, std::size_t pendingCount, const std::string& pendingMessageKey)
        {
            section.setCondition("if-failed", retry.has_value());
            section.setCondition("if-sending", !retry && pendingCount > 0);
            section.setCondition("if-all-sent", !retry && pendingCount == 0);

            std::optional<Wt::WString> detail;
            if (retry)
                detail = Wt::WString::tr("Lms.Settings.sync-detail-retry").arg(getFailureText(retry->failure)).arg(toLocalTimeString(retry->dateTime));
            else if (pendingCount > 0)
                detail = Wt::WString::trn(pendingMessageKey, pendingCount).arg(pendingCount);
            bindDetail(section, detail);
        }
    } // namespace

    void bindSaveDiscardButtons(Wt::WTemplateFormView* t, Wt::WFormModel* model, const std::function<bool()>& saveData, const std::function<void()>& loadData)
    {
        Wt::WPushButton* saveBtn{ t->bindWidget("save-btn", std::make_unique<Wt::WPushButton>(Wt::WString::tr("Lms.save"))) };
        Wt::WPushButton* discardBtn{ t->bindWidget("discard-btn", std::make_unique<Wt::WPushButton>(Wt::WString::tr("Lms.discard"))) };

        saveBtn->clicked().connect([=] {
            if (LmsApp->getUserType() == db::UserType::DEMO)
            {
                LmsApp->notifyMsg(notification::Type::Warning, Wt::WString::tr("Lms.Settings.demo-cannot-save"));
                return;
            }
            t->updateModel(model);
            if (model->validate())
            {
                if (saveData())
                    LmsApp->notifyMsg(notification::Type::Info, Wt::WString::tr("Lms.Settings.settings-saved"));
            }
            t->updateView(model);
        });

        discardBtn->clicked().connect([=] {
            loadData();
            model->validate();
            t->updateView(model);
        });
    }

    void showExportListensModal(const Wt::WString& backendName, std::function<void(const Wt::WDateTime& exportSince)> onSave)
    {
        auto modal{ std::make_unique<ListensModalTemplate>(Wt::WString::tr("Lms.Settings.template.export-listens")) };
        modal->addFunction("id", &Wt::WTemplate::Functions::id);
        modal->addFunction("tr", &Wt::WTemplate::Functions::tr);
        Wt::WWidget* modalPtr{ modal.get() };

        modal->bindString("title", Wt::WString::tr("Lms.Settings.export-listens-title").arg(backendName), Wt::TextFormat::Plain);
        modal->bindString("desc", Wt::WString::tr("Lms.Settings.export-listens-desc"), Wt::TextFormat::Plain);

        const Wt::WLocale& locale{ LmsApp->locale() };
        const Wt::WDate today{ locale.timeZone() ? Wt::WLocalDateTime::currentDateTime(locale).date() : Wt::WDate::currentDate() };

        Wt::WRadioButton* allBtn{ modal->bindNew<Wt::WRadioButton>("all-btn") };
        Wt::WRadioButton* sinceBtn{ modal->bindNew<Wt::WRadioButton>("since-btn") };

        Wt::WDateEdit* sinceDate{ modal->bindNew<Wt::WDateEdit>("since-date") };
        sinceDate->setNativeControl(true);
        sinceDate->setDate(today);
        sinceDate->setTop(today);
        sinceDate->validator()->setMandatory(true);
        sinceDate->setDisabled(true);

        Wt::WButtonGroup& selectGroup{ modal->getButtonGroup() };
        selectGroup.addButton(allBtn);
        selectGroup.addButton(sinceBtn);
        selectGroup.checkedChanged().connect([sinceDate, sinceBtn](Wt::WRadioButton* checked) {
            sinceDate->setDisabled(checked != sinceBtn);
        });
        allBtn->setChecked();

        modal->bindNew<Wt::WText>("all-count", getListenCountText(Wt::WDateTime{}), Wt::TextFormat::Plain);

        Wt::WText* sinceCount{ modal->bindNew<Wt::WText>("since-count", getListenCountText(toUTCStartOfDay(today, locale)), Wt::TextFormat::Plain) };
        // input, not change: some browsers fire change only once the field loses focus
        sinceDate->textInput().connect([=] {
            const Wt::WDate date{ sinceDate->date() };
            sinceCount->setText(date.isValid() ? getListenCountText(toUTCStartOfDay(date, locale)) : Wt::WString{});
        });

        modal->bindNew<Wt::WPushButton>("save-btn", Wt::WString::tr("Lms.save"))->clicked().connect([=, onSave = std::move(onSave)] {
            Wt::WDateTime exportSince;
            if (sinceBtn->isChecked())
            {
                if (sinceDate->validate() != Wt::ValidationState::Valid)
                    return;

                exportSince = toUTCStartOfDay(sinceDate->date(), locale);
            }

            LmsApp->getModalManager().dispose(modalPtr);
            onSave(exportSince);
            LmsApp->notifyMsg(notification::Type::Info, Wt::WString::tr("Lms.Settings.settings-saved"));
        });

        modal->bindNew<Wt::WPushButton>("cancel-btn", Wt::WString::tr("Lms.cancel"))->clicked().connect([=] {
            LmsApp->getModalManager().dispose(modalPtr);
        });

        LmsApp->getModalManager().show(std::move(modal));
    }

    void showImportListensModal(const Wt::WString& backendName, std::function<void(const Wt::WDateTime& importSince)> onImport)
    {
        auto modal{ std::make_unique<ListensModalTemplate>(Wt::WString::tr("Lms.Settings.template.import-listens")) };
        modal->addFunction("id", &Wt::WTemplate::Functions::id);
        modal->addFunction("tr", &Wt::WTemplate::Functions::tr);
        Wt::WWidget* modalPtr{ modal.get() };

        modal->bindString("title", Wt::WString::tr("Lms.Settings.import-listens-title").arg(backendName), Wt::TextFormat::Plain);
        modal->bindString("desc", Wt::WString::tr("Lms.Settings.import-listens-desc"), Wt::TextFormat::Plain);

        const Wt::WLocale& locale{ LmsApp->locale() };
        const Wt::WDate today{ locale.timeZone() ? Wt::WLocalDateTime::currentDateTime(locale).date() : Wt::WDate::currentDate() };

        Wt::WRadioButton* allBtn{ modal->bindNew<Wt::WRadioButton>("all-btn") };
        Wt::WRadioButton* sinceBtn{ modal->bindNew<Wt::WRadioButton>("since-btn") };

        Wt::WDateEdit* sinceDate{ modal->bindNew<Wt::WDateEdit>("since-date") };
        sinceDate->setNativeControl(true);
        sinceDate->setDate(today);
        sinceDate->setTop(today);
        sinceDate->validator()->setMandatory(true);
        sinceDate->setDisabled(true);

        Wt::WButtonGroup& selectGroup{ modal->getButtonGroup() };
        selectGroup.addButton(allBtn);
        selectGroup.addButton(sinceBtn);
        selectGroup.checkedChanged().connect([sinceDate, sinceBtn](Wt::WRadioButton* checked) {
            sinceDate->setDisabled(checked != sinceBtn);
        });
        allBtn->setChecked();

        modal->bindNew<Wt::WPushButton>("import-btn", Wt::WString::tr("Lms.import"))->clicked().connect([=, onImport = std::move(onImport)] {
            Wt::WDateTime importSince;
            if (sinceBtn->isChecked())
            {
                if (sinceDate->validate() != Wt::ValidationState::Valid)
                    return;

                importSince = toUTCStartOfDay(sinceDate->date(), locale);
            }

            LmsApp->getModalManager().dispose(modalPtr);
            onImport(importSince);
        });

        modal->bindNew<Wt::WPushButton>("cancel-btn", Wt::WString::tr("Lms.cancel"))->clicked().connect([=] {
            LmsApp->getModalManager().dispose(modalPtr);
        });

        LmsApp->getModalManager().show(std::move(modal));
    }

    bool hasPendingExports(db::ScrobblingBackend backend)
    {
        auto transaction{ LmsApp->getDbSession().createReadTransaction() };

        db::ListenBackendSync::FindParameters params;
        params.setUser(LmsApp->getUserId()).setBackend(backend).setSyncState(db::SyncState::PendingAdd).setRange(db::Range{ 0, 1 });
        return !db::ListenBackendSync::findIds(LmsApp->getDbSession(), params).empty();
    }

    bool hasPendingExports(db::FeedbackBackend backend)
    {
        auto transaction{ LmsApp->getDbSession().createReadTransaction() };

        db::TrackFeedbackBackendSync::FindParameters params;
        params.setUser(LmsApp->getUserId()).setBackend(backend).setSyncState(db::SyncState::PendingAdd).setRange(db::Range{ 0, 1 });
        return !db::TrackFeedbackBackendSync::findIds(LmsApp->getDbSession(), params).empty();
    }

    void updateListensSyncSection(Wt::WTemplate& section, db::ScrobblingBackend backend, const scrobbling::SyncStatus& status)
    {
        db::ISession& session{ LmsApp->getDbSession() };
        auto transaction{ session.createReadTransaction() };

        const db::User user{ LmsApp->getUser() };

        bool hasCredentials{};
        switch (backend)
        {
        case db::ScrobblingBackend::ListenBrainz:
            hasCredentials = !user.getListenBrainzToken().empty();
            break;
        case db::ScrobblingBackend::LastFm:
            hasCredentials = !user.getLastFmSessionKey().empty();
            break;
        }

        // without credentials, the settings above already tell what is missing
        section.setHidden(!user.getScrobblingBackends().contains(backend) || !hasCredentials);
        if (section.isHidden())
            return;

        db::ListenBackendSync::FindParameters params;
        params.setUser(user.getId()).setBackend(backend).setSyncState(db::SyncState::PendingAdd);
        const std::size_t pendingCount{ db::ListenBackendSync::getCount(session, params) };

        section.bindString("title", Wt::WString::tr("Lms.Settings.sync-listens"), Wt::TextFormat::Plain);
        bindSyncState(section, status.retry, pendingCount, "Lms.Settings.sync-detail-pending-listens");
    }

    void updateFeedbacksSyncSection(Wt::WTemplate& section, db::FeedbackBackend backend, const feedback::SyncStatus& status)
    {
        db::ISession& session{ LmsApp->getDbSession() };
        auto transaction{ session.createReadTransaction() };

        const db::User user{ LmsApp->getUser() };

        bool hasCredentials{};
        switch (backend)
        {
        case db::FeedbackBackend::ListenBrainz:
            hasCredentials = !user.getListenBrainzToken().empty();
            break;
        }

        // without credentials, the settings above already tell what is missing
        section.setHidden(!user.getFeedbackBackends().contains(backend) || !hasCredentials);
        if (section.isHidden())
            return;

        db::TrackFeedbackBackendSync::FindParameters params;
        params.setUser(user.getId()).setBackend(backend).setSyncState(db::SyncState::PendingAdd);
        const std::size_t pendingCount{ db::TrackFeedbackBackendSync::getCount(session, params) };

        section.bindString("title", Wt::WString::tr("Lms.Settings.sync-feedbacks"), Wt::TextFormat::Plain);
        bindSyncState(section, status.retry, pendingCount, "Lms.Settings.sync-detail-pending-feedbacks");
    }

    void updateSyncImportStatus(Wt::WTemplate& status, const std::optional<scrobbling::SyncStatus::Import>& listensImport, const std::optional<feedback::SyncStatus::Import>& feedbacksImport)
    {
        status.setHidden(!listensImport && !feedbacksImport);
        if (status.isHidden())
            return;

        const bool listensRunning{ listensImport && listensImport->state == scrobbling::SyncStatus::Import::State::Running };
        const bool feedbacksRunning{ feedbacksImport && feedbacksImport->state == feedback::SyncStatus::Import::State::Running };
        const bool listensFailed{ listensImport && listensImport->state == scrobbling::SyncStatus::Import::State::Failed };
        const bool feedbacksFailed{ feedbacksImport && feedbacksImport->state == feedback::SyncStatus::Import::State::Failed };

        const bool running{ listensRunning || feedbacksRunning };
        const bool failed{ !running && (listensFailed || feedbacksFailed) };
        status.setCondition("if-importing", running);
        status.setCondition("if-failed", failed);
        status.setCondition("if-imported", !running && !failed);

        std::optional<Wt::WString> detail;
        if (running)
        {
            if (listensRunning && listensImport->reachedDateTime.isValid())
                detail = Wt::WString::tr("Lms.Settings.sync-detail-importing-back-to").arg(toLocalDateString(listensImport->reachedDateTime));
        }
        else if (failed)
        {
            if (listensFailed && listensImport->failure)
                detail = getFailureText(*listensImport->failure);
            else if (feedbacksFailed && feedbacksImport->failure)
                detail = getFailureText(*feedbacksImport->failure);
        }
        else
        {
            // feedbacks are few: only new listens are worth a count
            const std::size_t listenCount{ listensImport ? listensImport->importedCount : 0 };
            const std::size_t feedbackCount{ feedbacksImport ? feedbacksImport->importedCount : 0 };
            if (listenCount > 0)
                detail = Wt::WString::trn("Lms.Settings.sync-detail-imported-listens", listenCount).arg(listenCount);
            else if (feedbackCount == 0)
                detail = Wt::WString::tr("Lms.Settings.sync-detail-imported-nothing");
        }
        bindDetail(status, detail);
    }
} // namespace lms::ui::utils
