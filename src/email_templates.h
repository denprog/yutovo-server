/*
 * Yutovo Server
 * Copyright (C) 2022-2026 Yutovo developers. All rights reserved.
 * This file is a part of the Yutovo project
 * SPDX-License-Identifier: AGPL-3.0-only
 */

#ifndef __EMAIL_TEMPLATES_H__
#define __EMAIL_TEMPLATES_H__

#include <string>

namespace yutovo_server
{

struct EmailTemplate
{
    std::string subject;
    std::string body_html;
};

class EmailTemplates
{
private:
    struct VerificationStrings
    {
        const char* subject;
        const char* greeting;
        const char* body1;
        const char* body2;
        const char* ignore;
        const char* sign;
    };

    enum VerificationKind
    {
        kRegisterVerification,
        kPasswordVerification,
        kEmailVerification
    };

    struct WelcomeStrings
    {
        const char* subject;
        const char* greeting;
        const char* congrats;
        const char* login_info;
        const char* full_access;
        const char* support;
        const char* sign;
    };

public:
    static EmailTemplate GetVerificationEmailTemplate(const std::string& action, const std::string& language);
    static EmailTemplate GetWelcomeEmailTemplate(const std::string& login, const std::string& name, const std::string& language);

private:
    static const VerificationStrings& GetVerificationStrings(VerificationKind kind, const std::string& language);
    static const WelcomeStrings& GetWelcomeStrings(const std::string& language);
    static std::string BuildVerificationHtml(const std::string& subject, const std::string& greeting, const std::string& body1,
        const std::string& body2, const std::string& ignore, const std::string& sign);
    static std::string BuildWelcomeHtml(const std::string& subject, const std::string& greeting, const std::string& congrats,
        const std::string& login_info, const std::string& full_access, const std::string& support, const std::string& sign);
    static std::string EscapeHtml(const std::string& value);
    static void ReplaceAll(std::string& text, const std::string& from, const std::string& to);
};

}

#endif
