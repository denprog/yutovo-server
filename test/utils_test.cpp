/*
 * Yutovo Server
 * Copyright (C) 2022-2026 Yutovo developers. All rights reserved.
 * This file is a part of the Yutovo project
 * SPDX-License-Identifier: AGPL-3.0-only
 */

#include <gtest/gtest.h>
#include <regex>
#include "mock.h"
#include "../src/utils.h"
#include "../src/email_templates.h"

namespace yutovo_server_test
{

using namespace drogon;

TEST(MailUtilsTest, is_email_valid)
{
    EXPECT_TRUE(yutovo_server::MailUtils::IsEmail("user@example.com"));
    EXPECT_TRUE(yutovo_server::MailUtils::IsEmail("first.last+tag@sub.domain.io"));
    EXPECT_TRUE(yutovo_server::MailUtils::IsEmail("a@b.ru"));
    EXPECT_TRUE(yutovo_server::MailUtils::IsEmail("no-reply@yutovo.ru"));
}

TEST(MailUtilsTest, is_email_invalid)
{
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail(""));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("no-at-sign.com"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("user@example"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("a@b.c"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("user @example.com"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("@example.com"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("user@-bad-.com"));
    //header and SMTP command injection payloads
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("a@b.com\r\nBcc: victim@example.com"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("a@b.com\nRCPT TO:<c@d.com>"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail("a@b.com "));
    //length limits
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail(std::string(65, 'a') + "@x.com"));
    EXPECT_FALSE(yutovo_server::MailUtils::IsEmail(std::string(255, 'a') + "@x.com"));
}

TEST(MailUtilsTest, strip_header_newlines)
{
    EXPECT_EQ(yutovo_server::MailUtils::StripHeaderNewlines("plain value"), "plain value");
    EXPECT_EQ(yutovo_server::MailUtils::StripHeaderNewlines("injected\r\nBcc: x@y.z"), "injectedBcc: x@y.z");
    EXPECT_EQ(yutovo_server::MailUtils::StripHeaderNewlines("a\r\nb\nc\rd"), "abcd");
    std::string with_nul = std::string("ab") + '\0' + "cd";
    EXPECT_EQ(yutovo_server::MailUtils::StripHeaderNewlines(with_nul), "abcd");
}

TEST(MailUtilsTest, encode_subject_ascii)
{
    EXPECT_EQ(yutovo_server::MailUtils::EncodeSubject("Simple subject"), "Simple subject");
    std::string encoded = yutovo_server::MailUtils::EncodeSubject("Ok\r\nBcc: victim@example.com");
    EXPECT_EQ(encoded, "OkBcc: victim@example.com");
    EXPECT_EQ(encoded.find('\r'), std::string::npos);
    EXPECT_EQ(encoded.find('\n'), std::string::npos);
}

TEST(MailUtilsTest, encode_subject_non_ascii)
{
    std::string encoded = yutovo_server::MailUtils::EncodeSubject("Смена пароля");
    EXPECT_NE(encoded.find("=?UTF-8?B?"), std::string::npos);
    EXPECT_NE(encoded.find("?="), std::string::npos);
    //only ASCII characters can remain in the encoded header
    for (char c : encoded)
        EXPECT_TRUE((unsigned char)c < 0x80);

    //a long non-ASCII subject is folded into several encoded-words
    std::string long_subject;
    for (int i = 0; i < 60; ++i)
        long_subject += "тема письма ";
    encoded = yutovo_server::MailUtils::EncodeSubject(long_subject);
    EXPECT_NE(encoded.find("=?UTF-8?B?"), std::string::npos);
    size_t start = 0;
    while (start < encoded.size())
    {
        size_t end = encoded.find("\r\n", start);
        size_t len = (end == std::string::npos ? encoded.size() : end) - start;
        EXPECT_TRUE(len <= 76) << len;
        start = (end == std::string::npos) ? encoded.size() : end + 2;
    }
}

TEST(MailUtilsTest, quoted_printable_encoding)
{
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("plain"), "plain");
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("a=b"), "a=3Db");
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode(".dot"), "=2Edot");
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("a.dot"), "a.dot");
    //existing line breaks stay hard breaks
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("line1\r\nline2"), "line1\r\nline2");
    //a lone LF must not create a break
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("a\nb"), "a=0Ab");
    //trailing spaces must be encoded
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("a "), "a=20");
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("a \r\nb"), "a=20\r\nb");
    //high bytes are encoded: "Я" in utf-8
    EXPECT_EQ(yutovo_server::MailUtils::QuotedPrintableEncode("\xD0\xAF"), "=D0=AF");
}

TEST(MailUtilsTest, quoted_printable_soft_breaks)
{
    std::string long_line(200, 'x');
    std::string encoded = yutovo_server::MailUtils::QuotedPrintableEncode(long_line);
    size_t start = 0;
    while (start < encoded.size())
    {
        size_t end = encoded.find("\r\n", start);
        size_t len = (end == std::string::npos ? encoded.size() : end) - start;
        EXPECT_TRUE(len <= 76) << len;
        start = (end == std::string::npos) ? encoded.size() : end + 2;
    }
    //removing the soft breaks restores the original line
    std::string unfolded = encoded;
    size_t p;
    while ((p = unfolded.find("=\r\n")) != std::string::npos)
        unfolded.erase(p, 3);
    EXPECT_EQ(unfolded, long_line);
}

TEST(MailUtilsTest, format_rfc5322_date)
{
    std::string date = yutovo_server::MailUtils::FormatRfc5322Date();
    //RFC 5322 date-time, e.g. "Sun, 13 Dec 2026 09:27:07 +0300"
    std::regex pattern("^(Mon|Tue|Wed|Thu|Fri|Sat|Sun), [0-3][0-9] (Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) "
        "[0-9]{4} [0-2][0-9]:[0-5][0-9]:[0-5][0-9] [+-][0-9]{4}$");
    EXPECT_TRUE(std::regex_match(date, pattern)) << date;
}

TEST(MailUtilsTest, generate_message_id)
{
    std::string id = yutovo_server::MailUtils::GenerateMessageId("no-reply@yutovo.ru");
    std::regex pattern("^<[0-9]+\\.[0-9A-F]{16}@yutovo\\.ru>$");
    EXPECT_TRUE(std::regex_match(id, pattern)) << id;
    //no header injection through the address
    std::string injected = yutovo_server::MailUtils::GenerateMessageId("user@example.com\r\nBcc: victim@example.com");
    EXPECT_EQ(injected.find('\r'), std::string::npos);
    EXPECT_EQ(injected.find('\n'), std::string::npos);
    //consecutive ids differ
    EXPECT_NE(id, yutovo_server::MailUtils::GenerateMessageId("no-reply@yutovo.ru"));
}

TEST(MailUtilsTest, email_code_check_accepts_live_code)
{
    using yutovo_server::MailUtils;
    auto verdict = 
        [](const std::string& stored, const std::string& submitted, int attempts, int64_t age)
        {
            return (int)MailUtils::Check(stored, submitted, attempts, age);
        };

    //the correct code is accepted while it is live, even next to the attempt limit
    EXPECT_EQ(verdict("123456", "123456", 0, 0), (int)MailUtils::Verdict::kAccepted);
    EXPECT_EQ(verdict("123456", "123456", MailUtils::max_attempts - 1, 10), (int)MailUtils::Verdict::kAccepted);
    //the boundary age is still live
    EXPECT_EQ(verdict("123456", "123456", 0, MailUtils::ttl_seconds), (int)MailUtils::Verdict::kAccepted);
}

TEST(MailUtilsTest, email_code_check_counts_attempts)
{
    using yutovo_server::MailUtils;
    auto verdict = 
        [](const std::string& stored, const std::string& submitted, int attempts, int64_t age)
        {
            return (int)MailUtils::Check(stored, submitted, attempts, age);
        };

    //a wrong code is rejected while the attempt limit is not reached
    for (int attempts = 0; attempts < MailUtils::max_attempts - 1; attempts++)
        EXPECT_EQ(verdict("123456", "654321", attempts, 10), (int)MailUtils::Verdict::kRejected) << attempts;

    //the wrong try that reaches the limit invalidates the code
    EXPECT_EQ(verdict("123456", "654321", MailUtils::max_attempts - 1, 10), (int)MailUtils::Verdict::kInvalidated);
    EXPECT_EQ(verdict("123456", "654321", MailUtils::max_attempts, 10), (int)MailUtils::Verdict::kInvalidated);
}

TEST(MailUtilsTest, email_code_check_invalidates_dead_code)
{
    using yutovo_server::MailUtils;
    auto verdict = 
        [](const std::string& stored, const std::string& submitted, int attempts, int64_t age)
        {
            return (int)MailUtils::Check(stored, submitted, attempts, age);
        };

    //an expired, absent or not yet issued code is dead regardless of the submitted value
    EXPECT_EQ(verdict("123456", "123456", 0, MailUtils::ttl_seconds + 1), (int)MailUtils::Verdict::kInvalidated);
    EXPECT_EQ(verdict("123456", "654321", 0, MailUtils::ttl_seconds + 1), (int)MailUtils::Verdict::kInvalidated);
    EXPECT_EQ(verdict("123456", "123456", 0, -1), (int)MailUtils::Verdict::kInvalidated);
    EXPECT_EQ(verdict("", "123456", 0, 10), (int)MailUtils::Verdict::kInvalidated);
    EXPECT_EQ(verdict("123456", "", 0, 10), (int)MailUtils::Verdict::kInvalidated);
}

TEST(EmailTemplatesTest, verification_templates)
{
    yutovo_server::EmailTemplate t = yutovo_server::EmailTemplates::GetVerificationEmailTemplate("register", "ru");
    EXPECT_EQ(t.subject, "Регистрация в Ютово");
    EXPECT_NE(t.body_html.find("EMAIL_CODE"), std::string::npos);
    EXPECT_NE(t.body_html.find("Подтвердите свою регистрацию"), std::string::npos);
    EXPECT_EQ(t.body_html.find("{{"), std::string::npos);

    t = yutovo_server::EmailTemplates::GetVerificationEmailTemplate("recover_password", "ru");
    EXPECT_EQ(t.subject, "Смена пароля");
    t = yutovo_server::EmailTemplates::GetVerificationEmailTemplate("change_password", "ru");
    EXPECT_EQ(t.subject, "Смена пароля");
    t = yutovo_server::EmailTemplates::GetVerificationEmailTemplate("change_email", "en");
    EXPECT_EQ(t.subject, "Changing e-mail");
    t = yutovo_server::EmailTemplates::GetVerificationEmailTemplate("register", "de");
    EXPECT_EQ(t.subject, "Registrierung bei Yutovo");

    //unknown values fall back to the registration template in english
    t = yutovo_server::EmailTemplates::GetVerificationEmailTemplate("register", "xx");
    EXPECT_EQ(t.subject, "Register code");
    t = yutovo_server::EmailTemplates::GetVerificationEmailTemplate("unknown", "fr");
    EXPECT_EQ(t.subject, "Inscription sur Yutovo");
}

TEST(EmailTemplatesTest, welcome_template)
{
    yutovo_server::EmailTemplate t = yutovo_server::EmailTemplates::GetWelcomeEmailTemplate("<b>&User1</b>", "A & B", "en");
    EXPECT_EQ(t.subject, "Registration on Yutovo");
    //the user-supplied login and name are interpolated as text, never as html
    EXPECT_EQ(t.body_html.find("<b>&User1</b>"), std::string::npos);
    EXPECT_NE(t.body_html.find("Welcome, A &amp; B!"), std::string::npos);
    EXPECT_NE(t.body_html.find("Your login: &lt;b&gt;&amp;User1&lt;/b&gt;."), std::string::npos);
    EXPECT_NE(t.body_html.find("mailto:support@yutovo.ru"), std::string::npos);
    EXPECT_EQ(t.body_html.find("{{"), std::string::npos);

    //an empty name falls back to the login
    t = yutovo_server::EmailTemplates::GetWelcomeEmailTemplate("User1", "", "en");
    EXPECT_NE(t.body_html.find("Welcome, User1!"), std::string::npos);

    t = yutovo_server::EmailTemplates::GetWelcomeEmailTemplate("User1", "Name", "ru");
    EXPECT_EQ(t.subject, "Регистрация в Ютово");
    EXPECT_NE(t.body_html.find("Ваш логин: User1."), std::string::npos);
    EXPECT_NE(t.body_html.find("Добро пожаловать, Name!"), std::string::npos);
}

//The handler must reject invalid recipients before any SMTP activity
TEST_F(AuthTest, send_email_code_wrong_email)
{
    auto client = HttpClient::newHttpClient(address);
    client->enableCookies(true);

    StartPage(client);

    Json::Value body;
    body["email"] = "a@b.com\r\nBcc: victim@example.com";
    body["captcha"] = "0";
    body["action"] = "register";
    auto req = HttpRequest::newHttpJsonRequest(body);
    req->setMethod(drogon::Post);
    req->setPath("/auth/send-email-code");

    auto resp = client->sendRequest(req);
    ReqResult& res = resp.first;
    HttpResponsePtr& r = resp.second;
    ASSERT_TRUE(res == ReqResult::Ok) << res;
    EXPECT_TRUE(r->getStatusCode() == k400BadRequest) << r->getStatusCode();
}

TEST_F(AuthTest, send_email_code_not_an_email)
{
    auto client = HttpClient::newHttpClient(address);
    client->enableCookies(true);

    StartPage(client);

    Json::Value body;
    body["email"] = "not-an-email";
    body["login"] = "User1";
    body["captcha"] = "0";
    auto req = HttpRequest::newHttpJsonRequest(body);
    req->setMethod(drogon::Post);
    req->setPath("/auth/send-email-code");

    auto resp = client->sendRequest(req);
    ReqResult& res = resp.first;
    HttpResponsePtr& r = resp.second;
    ASSERT_TRUE(res == ReqResult::Ok) << res;
    EXPECT_TRUE(r->getStatusCode() == k400BadRequest) << r->getStatusCode();
}

}
