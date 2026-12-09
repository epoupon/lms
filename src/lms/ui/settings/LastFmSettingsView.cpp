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

#include "LastFmSettingsView.hpp"

#include <chrono>
#include <memory>
#include <string>

#include <Wt/WAnchor.h>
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
#include "core/String.hpp"
#include "database/ISession.hpp"
#include "database/objects/Listen.hpp"
#include "database/objects/User.hpp"
#include "services/scrobbling/IScrobblingService.hpp"

#include "LmsApplication.hpp"
#include "ModalManager.hpp"

#include "SettingsViewUtils.hpp"

namespace lms::ui
{
    namespace
    {
        class LastFmSettingsModel : public Wt::WFormModel
        {
        public:
            static inline const Field EnableScrobblingField{ "enable-scrobbling" };

            LastFmSettingsModel()
            {
                addField(EnableScrobblingField);

                loadData();
            }

            // turning scrobbling on while there are existing listens that could be sent
            bool needsExportChoice() const
            {
                auto transaction{ LmsApp->getDbSession().createReadTransaction() };

                if (LmsApp->getUser().getScrobblingBackends().contains(db::ScrobblingBackend::LastFm) || Wt::asNumber(value(EnableScrobblingField)) == 0)
                    return false;

                return !db::Listen::findIds(LmsApp->getDbSession(), db::Listen::FindParameters{}.setUser(LmsApp->getUserId()).setRange(db::Range{ 0, 1 })).empty();
            }

            // exportSince only matters when turning scrobbling on
            void saveData(const Wt::WDateTime& exportSince)
            {
                db::UserId userId;
                bool scrobblingTurnedOn{};
                bool scrobblingTurnedOff{};

                {
                    auto transaction{ LmsApp->getDbSession().createWriteTransaction() };
                    db::User user{ LmsApp->getUser() };
                    userId = user.getId();

                    const bool wasScrobblingEnabled{ user.getScrobblingBackends().contains(db::ScrobblingBackend::LastFm) };
                    const bool scrobblingEnabled{ Wt::asNumber(value(EnableScrobblingField)) != 0 };

                    core::EnumSet<db::ScrobblingBackend> scrobblingBackends{ user.getScrobblingBackends() };
                    if (scrobblingEnabled)
                        scrobblingBackends.insert(db::ScrobblingBackend::LastFm);
                    else
                        scrobblingBackends.erase(db::ScrobblingBackend::LastFm);
                    user.setScrobblingBackends(scrobblingBackends);
                    db::User::update(LmsApp->getDbSession(), user);

                    scrobblingTurnedOn = !wasScrobblingEnabled && scrobblingEnabled;
                    scrobblingTurnedOff = wasScrobblingEnabled && !scrobblingEnabled;
                }

                if (scrobblingTurnedOn)
                    core::Service<scrobbling::IScrobblingService>::get()->requestImmediateExport(userId, db::ScrobblingBackend::LastFm, exportSince);
                else if (scrobblingTurnedOff)
                    core::Service<scrobbling::IScrobblingService>::get()->resetExports(userId, db::ScrobblingBackend::LastFm);
            }

            void loadData()
            {
                auto transaction{ LmsApp->getDbSession().createReadTransaction() };
                const db::User user{ LmsApp->getUser() };

                setValue(EnableScrobblingField, user.getScrobblingBackends().contains(db::ScrobblingBackend::LastFm));
            }
        };
    } // namespace

    LastFmSettingsView::LastFmSettingsView()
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

    void LastFmSettingsView::refreshView()
    {
        if (!wApp->internalPathMatches("/settings/lastfm"))
        {
            _syncRefreshTimer.stop();
            return;
        }

        clear();
        refreshForm();
        refreshAccountCard();
        addSyncCard();
        refreshSyncCard();
        _syncRefreshTimer.start();
    }

    void LastFmSettingsView::refreshForm()
    {
        auto* t{ addNew<Wt::WTemplateFormView>(Wt::WString::tr("Lms.Settings.lastfm.template.form")) };
        auto model{ std::make_shared<LastFmSettingsModel>() };

        t->setFormWidget(LastFmSettingsModel::EnableScrobblingField, std::make_unique<Wt::WCheckBox>());

        const auto save{ [model, this](const Wt::WDateTime& exportSince) {
            model->saveData(exportSince);
            updateAccountCardVisibility();
            refreshSyncCard();
        } };

        utils::bindSaveDiscardButtons(
            t, model.get(),
            [model, save] {
                if (model->needsExportChoice())
                {
                    utils::showExportListensModal(Wt::WString::tr("Lms.Settings.lastfm"), save);
                    return false;
                }

                save(Wt::WDateTime{});
                return true;
            },
            [model] { model->loadData(); });
        t->updateView(model.get());
    }

    void LastFmSettingsView::updateAccountCardVisibility()
    {
        auto transaction{ LmsApp->getDbSession().createReadTransaction() };
        _accountCard->setHidden(!LmsApp->getUser().getScrobblingBackends().contains(db::ScrobblingBackend::LastFm));
    }

    void LastFmSettingsView::refreshAccountCard()
    {
        _accountCard = addNew<Wt::WTemplate>(Wt::WString::tr("Lms.Settings.lastfm.template.card"));
        Wt::WTemplate* lastFmCard{ _accountCard };
        lastFmCard->addFunction("tr", &Wt::WTemplate::Functions::tr);

        updateAccountCardVisibility();

        const bool linked{ [&] {
            auto transaction{ LmsApp->getDbSession().createReadTransaction() };
            return !LmsApp->getUser().getLastFmSessionKey().empty();
        }() };

        lastFmCard->setCondition("if-linked", linked);
        lastFmCard->setCondition("if-unlinked", !linked);

        if (linked)
        {
            auto* unlinkBtn{ lastFmCard->bindNew<Wt::WPushButton>("unlink-btn", Wt::WString::tr("Lms.Settings.lastfm-unlink")) };
            unlinkBtn->clicked().connect(this, [this] {
                auto modal{ std::make_unique<Wt::WTemplate>(Wt::WString::tr("Lms.Settings.lastfm.template.unlink-confirm")) };
                modal->addFunction("tr", &Wt::WTemplate::Functions::tr);
                Wt::WTemplate* modalPtr{ modal.get() };
                modal->bindNew<Wt::WPushButton>("confirm-btn", Wt::WString::tr("Lms.Settings.lastfm-unlink"))
                    ->clicked()
                    .connect(this, [this, modalPtr] {
                        {
                            auto transaction{ LmsApp->getDbSession().createWriteTransaction() };
                            db::User user{ LmsApp->getUser() };
                            user.setLastFmSessionKey("");
                            db::User::update(LmsApp->getDbSession(), user);
                        }
                        LmsApp->getModalManager().dispose(modalPtr);
                        refreshView();
                    });
                modal->bindNew<Wt::WPushButton>("cancel-btn", Wt::WString::tr("Lms.cancel"))
                    ->clicked()
                    .connect([modalPtr] { LmsApp->getModalManager().dispose(modalPtr); });
                LmsApp->getModalManager().show(std::move(modal));
            });
        }
        else
        {
            auto* linkBtn{ lastFmCard->bindNew<Wt::WPushButton>("link-btn", Wt::WString::tr("Lms.Settings.lastfm-link")) };
            linkBtn->clicked().connect(this, [this] { showLinkModal(); });
        }
    }

    void LastFmSettingsView::addSyncCard()
    {
        _syncCard = addNew<Wt::WTemplate>(Wt::WString::tr("Lms.Settings.lastfm.template.sync-card"));
        _syncCard->addFunction("tr", &Wt::WTemplate::Functions::tr);

        _listensSection = _syncCard->bindNew<Wt::WTemplate>("listens", Wt::WString::tr("Lms.Settings.template.sync-section"));
        _listensSection->addFunction("tr", &Wt::WTemplate::Functions::tr);
    }

    void LastFmSettingsView::refreshSyncCard()
    {
        const scrobbling::SyncStatus status{ core::Service<scrobbling::IScrobblingService>::get()->getSyncStatus(LmsApp->getUserId(), db::ScrobblingBackend::LastFm) };

        utils::updateListensSyncSection(*_listensSection, db::ScrobblingBackend::LastFm, status);
        _syncCard->setHidden(_listensSection->isHidden());
    }

    void LastFmSettingsView::showLinkModal()
    {
        auto modal{ std::make_unique<Wt::WTemplate>(Wt::WString::tr("Lms.Settings.lastfm.template.link-modal")) };
        modal->addFunction("tr", &Wt::WTemplate::Functions::tr);
        Wt::WTemplate* modalPtr{ modal.get() };

        auto* apiKeyEdit{ modal->bindNew<Wt::WLineEdit>("api-key") };
        auto* apiSecretEdit{ modal->bindNew<Wt::WLineEdit>("api-secret") };
        apiSecretEdit->setEchoMode(Wt::EchoMode::Password);

        // pre-fill from DB if credentials already exist
        {
            auto transaction{ LmsApp->getDbSession().createReadTransaction() };
            const db::User user{ LmsApp->getUser() };
            if (const auto key{ user.getLastFmApiKey() }; !key.empty())
                apiKeyEdit->setValueText(Wt::WString::fromUTF8(std::string{ key }));
            if (const auto secret{ user.getLastFmApiSecret() }; !secret.empty())
                apiSecretEdit->setValueText(Wt::WString::fromUTF8(std::string{ secret }));
        }

        auto* visBtn{ modal->bindNew<Wt::WPushButton>("api-secret-visibility-btn", Wt::WString::tr("Lms.template.toggle-visibility-btn"), Wt::TextFormat::XHTML) };
        visBtn->clicked().connect([apiSecretEdit] {
            apiSecretEdit->setEchoMode(apiSecretEdit->echoMode() == Wt::EchoMode::Password ? Wt::EchoMode::Normal : Wt::EchoMode::Password);
        });

        auto* authAnchorContainer{ modal->bindNew<Wt::WContainerWidget>("auth-anchor-container") };
        authAnchorContainer->hide();

        auto* authorizeBtn{ modal->bindNew<Wt::WPushButton>("authorize-btn", Wt::WString::tr("Lms.Settings.lastfm-authorize")) };
        auto* doneBtn{ modal->bindNew<Wt::WPushButton>("done-btn", Wt::WString::tr("Lms.Settings.lastfm-done")) };
        doneBtn->hide();

        auto* cancelBtn{ modal->bindNew<Wt::WPushButton>("cancel-btn", Wt::WString::tr("Lms.cancel")) };
        cancelBtn->clicked().connect([modalPtr] {
            LmsApp->getModalManager().dispose(modalPtr);
        });

        authorizeBtn->clicked().connect([=] {
            const std::string apiKey{ apiKeyEdit->valueText().toUTF8() };
            const std::string apiSecret{ apiSecretEdit->valueText().toUTF8() };

            if (apiKey.empty() || apiSecret.empty())
            {
                LmsApp->notifyMsg(notification::Type::Warning, Wt::WString::tr("Lms.Settings.lastfm-missing-credentials"));
                return;
            }

            const std::string sessionId{ wApp->sessionId() };
            const db::UserId userId{ LmsApp->getUserId() };

            core::Service<scrobbling::IScrobblingService>::get()->initiateLastFmLink(
                userId, apiKey, apiSecret,
                [sessionId, authAnchorContainer, authorizeBtn, doneBtn](std::string_view authUrl) {
                    LmsApplication::post(sessionId, [=, url = std::string{ authUrl }] {
                        wApp->doJavaScript("window.open('" + core::stringUtils::jsEscape(url) + "', '_blank');");
                        Wt::WLink link{ url };
                        link.setTarget(Wt::LinkTarget::NewWindow);
                        authAnchorContainer->addNew<Wt::WAnchor>(link, Wt::WString::tr("Lms.Settings.lastfm-auth-url"));
                        authAnchorContainer->show();
                        authorizeBtn->hide();
                        doneBtn->show();
                        wApp->triggerUpdate();
                    });
                },
                [sessionId] {
                    LmsApplication::post(sessionId, [] {
                        LmsApp->notifyMsg(notification::Type::Warning, Wt::WString::tr("Lms.Settings.lastfm-auth-error"));
                        wApp->triggerUpdate();
                    });
                });
        });

        doneBtn->clicked().connect([=, this] {
            const std::string sessionId{ wApp->sessionId() };
            const db::UserId userId{ LmsApp->getUserId() };

            core::Service<scrobbling::IScrobblingService>::get()->continueLastFmLink(
                userId,
                [sessionId, userId, modalPtr, this] {
                    // older listens were already queued as chosen when the backend was turned on: just send them now
                    core::Service<scrobbling::IScrobblingService>::get()->requestImmediateExport(userId, db::ScrobblingBackend::LastFm, Wt::WDateTime::currentDateTime());
                    LmsApplication::post(sessionId, [sessionId, modalPtr, this] {
                        LmsApp->getModalManager().dispose(modalPtr);
                        refreshView();
                        wApp->triggerUpdate();
                        if (utils::hasPendingExports(db::ScrobblingBackend::LastFm))
                            LmsApp->notifyMsg(notification::Type::Info, Wt::WString::tr("Lms.Settings.export-started"));
                    });
                },
                [sessionId] {
                    LmsApplication::post(sessionId, [] {
                        LmsApp->notifyMsg(notification::Type::Warning, Wt::WString::tr("Lms.Settings.lastfm-auth-error"));
                        wApp->triggerUpdate();
                    });
                });
        });

        LmsApp->getModalManager().show(std::move(modal));
    }
} // namespace lms::ui
