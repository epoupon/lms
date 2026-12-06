/*
 * Copyright (C) 2020 Emweb bv, Herent, Belgium.
 *
 * See the LICENSE file for terms of use.
 */

#include "LmsTheme.hpp"

#include <Wt/WApplication.h>
#include <Wt/WLinkedCssStyleSheet.h>

#include "core/Version.hpp"

namespace lms::ui
{
    namespace
    {
        // Wt serves docroot files with max-age=3600: a new URL per version makes browsers fetch them again right after an upgrade
        std::string addVersion(std::string_view url)
        {
            return std::string{ url } + "?v=" + std::string{ core::getVersion() };
        }
    } // namespace

    void LmsTheme::init(Wt::WApplication* app) const
    {
        app->require(addVersion("js/bootstrap.bundle.min.js"));
    }

    std::string LmsTheme::name() const
    {
        return "bootstrap5";
    }

    std::string LmsTheme::resourcesUrl() const
    {
        return "";
    }

    std::vector<Wt::WLinkedCssStyleSheet> LmsTheme::styleSheets() const
    {
        static const std::vector<Wt::WLinkedCssStyleSheet> files{
            { addVersion("css/bootstrap.solar.min.css") }, // TODO parametrize this
            { addVersion("css/lms.css") },
        };

        return files;
    }

    void LmsTheme::applyValidationStyle(Wt::WWidget* widget, const Wt::WValidator::Result& validation, Wt::WFlags<Wt::ValidationStyleFlag> styles) const
    {
        {
            const bool validStyle{ (validation.state() == Wt::ValidationState::Valid) && styles.test(Wt::ValidationStyleFlag::ValidStyle) };
            widget->toggleStyleClass("is-valid", validStyle);
        }

        {
            const bool invalidStyle{ (validation.state() != Wt::ValidationState::Valid) && styles.test(Wt::ValidationStyleFlag::InvalidStyle) };
            widget->toggleStyleClass("is-invalid", invalidStyle);
        }
    }

} // namespace lms::ui
