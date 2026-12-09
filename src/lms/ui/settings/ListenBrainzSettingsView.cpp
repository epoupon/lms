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

#include "ListenBrainzSettingsView.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include <Wt/WCheckBox.h>
#include <Wt/WContainerWidget.h>
#include <Wt/WDateTime.h>
#include <Wt/WFormModel.h>
#include <Wt/WLineEdit.h>
#include <Wt/WPushButton.h>
#include <Wt/WString.h>
#include <Wt/WTemplate.h>
#include <Wt/WTemplateFormView.h>

#include "core/EnumSet.hpp"
#include "core/Service.hpp"
#include "database/ISession.hpp"
#include "database/objects/Listen.hpp"
#include "database/objects/User.hpp"
#include "services/feedback/IFeedbackService.hpp"
#include "services/scrobbling/IScrobblingService.hpp"

#include "LmsApplication.hpp"
#include "common/MandatoryValidator.hpp"

#include "SettingsViewUtils.hpp"

namespace lms::ui
{
    namespace
    {
        class ListenBrainzSettingsModel : public Wt::WFormModel
        {
        public:
            static inline const Field EnableScrobblingField{ "enable-scrobbling" };
            static inline const Field EnableFeedbackField{ "enable-feedback" };
            static inline const Field TokenField{ "token" };

            struct SaveResult
            {
                bool scrobblingTurnedOn{};
                bool feedbackTurnedOn{};
            };

            // turning scrobbling on while there are existing listens that could be sent
            bool needsExportChoice() const
            {
                auto transaction{ LmsApp->getDbSession().createReadTransaction() };

                if (LmsApp->getUser().getScrobblingBackends().contains(db::ScrobblingBackend::ListenBrainz) || Wt::asNumber(value(EnableScrobblingField)) == 0)
                    return false;

                return !db::Listen::findIds(LmsApp->getDbSession(), db::Listen::FindParameters{}.setUser(LmsApp->getUserId()).setRange(db::Range{ 0, 1 })).empty();
            }

            ListenBrainzSettingsModel()
            {
                addField(EnableScrobblingField);
                addField(EnableFeedbackField);
                addField(TokenField);

                setValidator(EnableScrobblingField, createMandatoryValidator());
                setValidator(EnableFeedbackField, createMandatoryValidator());
                setValidator(TokenField, createMandatoryValidator());

                loadData();
            }

            // exportSince only matters when turning scrobbling on
            SaveResult saveData(const Wt::WDateTime& exportSince)
            {
                db::UserId userId;
                bool scrobblingTurnedOn{};
                bool scrobblingTurnedOff{};
                bool feedbackTurnedOn{};
                bool feedbackTurnedOff{};
                bool scrobblingTokenChanged{};
                bool feedbackTokenChanged{};

                {
                    auto transaction{ LmsApp->getDbSession().createWriteTransaction() };
                    db::User user{ LmsApp->getUser() };
                    userId = user.getId();

                    const bool wasScrobblingEnabled{ user.getScrobblingBackends().contains(db::ScrobblingBackend::ListenBrainz) };
                    const bool wasFeedbackEnabled{ user.getFeedbackBackends().contains(db::FeedbackBackend::ListenBrainz) };

                    const bool scrobblingEnabled{ Wt::asNumber(value(EnableScrobblingField)) != 0 };
                    const bool feedbackEnabled{ Wt::asNumber(value(EnableFeedbackField)) != 0 };

                    core::EnumSet<db::ScrobblingBackend> scrobblingBackends{ user.getScrobblingBackends() };
                    if (scrobblingEnabled)
                        scrobblingBackends.insert(db::ScrobblingBackend::ListenBrainz);
                    else
                        scrobblingBackends.erase(db::ScrobblingBackend::ListenBrainz);

                    user.setScrobblingBackends(scrobblingBackends);

                    core::EnumSet<db::FeedbackBackend> feedbackBackends{ user.getFeedbackBackends() };
                    if (feedbackEnabled)
                        feedbackBackends.insert(db::FeedbackBackend::ListenBrainz);
                    else
                        feedbackBackends.erase(db::FeedbackBackend::ListenBrainz);

                    user.setFeedbackBackends(feedbackBackends);

                    const std::string token{ Wt::asString(value(TokenField)).toUTF8() };
                    const bool tokenChanged{ user.getListenBrainzToken() != token };
                    user.setListenBrainzToken(token);
                    db::User::update(LmsApp->getDbSession(), user);

                    scrobblingTurnedOn = !wasScrobblingEnabled && scrobblingEnabled && !token.empty();
                    scrobblingTurnedOff = wasScrobblingEnabled && !scrobblingEnabled;
                    feedbackTurnedOn = !wasFeedbackEnabled && feedbackEnabled && !token.empty();
                    feedbackTurnedOff = wasFeedbackEnabled && !feedbackEnabled;
                    scrobblingTokenChanged = wasScrobblingEnabled && scrobblingEnabled && tokenChanged && !token.empty();
                    feedbackTokenChanged = wasFeedbackEnabled && feedbackEnabled && tokenChanged && !token.empty();
                }

                if (scrobblingTurnedOn)
                    core::Service<scrobbling::IScrobblingService>::get()->requestImmediateExport(userId, db::ScrobblingBackend::ListenBrainz, exportSince);
                else if (scrobblingTurnedOff)
                    core::Service<scrobbling::IScrobblingService>::get()->resetExports(userId, db::ScrobblingBackend::ListenBrainz);
                else if (scrobblingTokenChanged) // may fix what made the export wait before retrying: send now, nothing new to queue
                    core::Service<scrobbling::IScrobblingService>::get()->requestImmediateExport(userId, db::ScrobblingBackend::ListenBrainz, Wt::WDateTime::currentDateTime());

                if (feedbackTurnedOn || feedbackTokenChanged)
                    core::Service<feedback::IFeedbackService>::get()->requestImmediateExport(userId, db::FeedbackBackend::ListenBrainz);
                else if (feedbackTurnedOff)
                    core::Service<feedback::IFeedbackService>::get()->resetExports(userId, db::FeedbackBackend::ListenBrainz);

                return { scrobblingTurnedOn, feedbackTurnedOn };
            }

            void loadData()
            {
                auto transaction{ LmsApp->getDbSession().createReadTransaction() };
                const db::User user{ LmsApp->getUser() };

                const bool enableScrobbling{ user.getScrobblingBackends().contains(db::ScrobblingBackend::ListenBrainz) };
                const bool enableFeedback{ user.getFeedbackBackends().contains(db::FeedbackBackend::ListenBrainz) };

                setValue(EnableScrobblingField, enableScrobbling);
                setValue(EnableFeedbackField, enableFeedback);

                if (const auto token{ user.getListenBrainzToken() }; !token.empty())
                    setValue(TokenField, Wt::WString::fromUTF8(std::string{ token }));

                updateFieldStates(enableScrobbling, enableFeedback);
            }

            void updateFieldStates(bool enableScrobbling, bool enableFeedback)
            {
                const bool needsToken{ enableScrobbling || enableFeedback };
                setReadOnly(TokenField, !needsToken);
                validator(TokenField)->setMandatory(needsToken);
            }
        };
    } // namespace

    ListenBrainzSettingsView::ListenBrainzSettingsView()
    {
        _syncRefreshTimer.setInterval(std::chrono::seconds{ 3 });
        _syncRefreshTimer.timeout().connect(this, [this] {
            refreshSyncCard();
        });

        wApp->internalPathChanged().connect(this, [this] {
            refreshView();
        });

        refreshView();
    }

    void ListenBrainzSettingsView::refreshView()
    {
        if (!wApp->internalPathMatches("/settings/listenbrainz"))
        {
            _syncRefreshTimer.stop();
            return;
        }

        clear();
        refreshForm();
        addSyncCard();
        refreshSyncCard();
        _syncRefreshTimer.start();
    }

    void ListenBrainzSettingsView::refreshForm()
    {
        auto* t{ addNew<Wt::WTemplateFormView>(Wt::WString::tr("Lms.Settings.listenbrainz.template.form")) };
        auto model{ std::make_shared<ListenBrainzSettingsModel>() };

        t->setFormWidget(ListenBrainzSettingsModel::EnableScrobblingField, std::make_unique<Wt::WCheckBox>());
        t->setFormWidget(ListenBrainzSettingsModel::EnableFeedbackField, std::make_unique<Wt::WCheckBox>());

        {
            auto tokenEdit{ std::make_unique<Wt::WLineEdit>() };
            Wt::WLineEdit* tokenPtr{ tokenEdit.get() };
            tokenPtr->setEchoMode(Wt::EchoMode::Password);
            t->setFormWidget(ListenBrainzSettingsModel::TokenField, std::move(tokenEdit));

            auto visBtn{ std::make_unique<Wt::WPushButton>(Wt::WString::tr("Lms.template.toggle-visibility-btn"), Wt::TextFormat::XHTML) };
            visBtn->clicked().connect(this, [tokenPtr] {
                tokenPtr->setEchoMode(tokenPtr->echoMode() == Wt::EchoMode::Password ? Wt::EchoMode::Normal : Wt::EchoMode::Password);
            });
            t->bindWidget("token-visibility-btn", std::move(visBtn));
        }

        const auto save{ [model, this](const Wt::WDateTime& exportSince) {
            const auto result{ model->saveData(exportSince) };
            refreshSyncCard();
            if ((result.scrobblingTurnedOn && utils::hasPendingExports(db::ScrobblingBackend::ListenBrainz))
                || (result.feedbackTurnedOn && utils::hasPendingExports(db::FeedbackBackend::ListenBrainz)))
                LmsApp->notifyMsg(notification::Type::Info, Wt::WString::tr("Lms.Settings.export-started"));
        } };

        utils::bindSaveDiscardButtons(
            t, model.get(),
            [model, save] {
                if (model->needsExportChoice())
                {
                    utils::showExportListensModal(Wt::WString::tr("Lms.Settings.listenbrainz"), save);
                    return false;
                }

                save(Wt::WDateTime{});
                return true;
            },
            [model] { model->loadData(); });
        t->updateView(model.get());
    }

    void ListenBrainzSettingsView::addSyncCard()
    {
        _syncCard = addNew<Wt::WTemplate>(Wt::WString::tr("Lms.Settings.listenbrainz.template.sync-card"));
        _syncCard->addFunction("tr", &Wt::WTemplate::Functions::tr);

        _listensSection = _syncCard->bindNew<Wt::WTemplate>("listens", Wt::WString::tr("Lms.Settings.template.sync-section"));
        _listensSection->addFunction("tr", &Wt::WTemplate::Functions::tr);
        _feedbacksSection = _syncCard->bindNew<Wt::WTemplate>("feedbacks", Wt::WString::tr("Lms.Settings.template.sync-section"));
        _feedbacksSection->addFunction("tr", &Wt::WTemplate::Functions::tr);

        _importBtn = _syncCard->bindNew<Wt::WPushButton>("import-btn", Wt::WString::tr("Lms.Settings.listenbrainz-import"));
        _importBtn->clicked().connect(this, [this] {
            const auto startImport{ [this](const Wt::WDateTime& importSince) {
                // each service ignores what is not enabled. Feedbacks are few and importing one again is harmless: all of them
                core::Service<scrobbling::IScrobblingService>::get()->requestImmediateImport(LmsApp->getUserId(), db::ScrobblingBackend::ListenBrainz, importSince);
                core::Service<feedback::IFeedbackService>::get()->requestImmediateImport(LmsApp->getUserId(), db::FeedbackBackend::ListenBrainz);
                // the imports report they run a bit later
                _importBtn->disable();
                LmsApp->notifyMsg(notification::Type::Info, Wt::WString::tr("Lms.Settings.listenbrainz-import-started"));
            } };

            bool scrobblingEnabled{};
            {
                auto transaction{ LmsApp->getDbSession().createReadTransaction() };
                scrobblingEnabled = LmsApp->getUser().getScrobblingBackends().contains(db::ScrobblingBackend::ListenBrainz);
            }

            if (scrobblingEnabled)
                utils::showImportListensModal(Wt::WString::tr("Lms.Settings.listenbrainz"), startImport);
            else
                startImport(Wt::WDateTime{});
        });

        _importStatus = _syncCard->bindNew<Wt::WTemplate>("import-status", Wt::WString::tr("Lms.Settings.template.sync-import"));
        _importStatus->addFunction("tr", &Wt::WTemplate::Functions::tr);
    }

    void ListenBrainzSettingsView::refreshSyncCard()
    {
        const scrobbling::SyncStatus listensStatus{ core::Service<scrobbling::IScrobblingService>::get()->getSyncStatus(LmsApp->getUserId(), db::ScrobblingBackend::ListenBrainz) };
        const feedback::SyncStatus feedbacksStatus{ core::Service<feedback::IFeedbackService>::get()->getSyncStatus(LmsApp->getUserId(), db::FeedbackBackend::ListenBrainz) };

        utils::updateListensSyncSection(*_listensSection, db::ScrobblingBackend::ListenBrainz, listensStatus);
        utils::updateFeedbacksSyncSection(*_feedbacksSection, db::FeedbackBackend::ListenBrainz, feedbacksStatus);
        _syncCard->setHidden(_listensSection->isHidden() && _feedbacksSection->isHidden());

        // an import made before the backend got turned off is no longer relevant
        const std::optional<scrobbling::SyncStatus::Import> listensImport{ _listensSection->isHidden() ? std::nullopt : listensStatus.lastImport };
        const std::optional<feedback::SyncStatus::Import> feedbacksImport{ _feedbacksSection->isHidden() ? std::nullopt : feedbacksStatus.lastImport };

        utils::updateSyncImportStatus(*_importStatus, listensImport, feedbacksImport);

        const bool importingListens{ listensImport && listensImport->state == scrobbling::SyncStatus::Import::State::Running };
        const bool importingFeedbacks{ feedbacksImport && feedbacksImport->state == feedback::SyncStatus::Import::State::Running };
        _importBtn->setDisabled(importingListens || importingFeedbacks);
    }
} // namespace lms::ui
