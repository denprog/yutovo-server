/*
 * Yutovo Server
 * Copyright (C) 2022-2026 Yutovo developers. All rights reserved.
 * This file is a part of the Yutovo project
 * SPDX-License-Identifier: AGPL-3.0-only
 */

#include <gtest/gtest.h>
#include "mock.h"

namespace yutovo_server_test
{

using namespace drogon;
using namespace std::chrono_literals;

//Create a session without login by access on "/"
TEST_F(SessionTest, session1)
{
    auto client = HttpClient::newHttpClient(address);
    client->enableCookies(true);

    auto req = HttpRequest::newHttpRequest();
    req->setMethod(drogon::Get);
    req->setPath("/");

    auto resp = client->sendRequest(req);
    ReqResult& res = resp.first;
    HttpResponsePtr& r = resp.second;
    ASSERT_TRUE(res == ReqResult::Ok) << res;
    ASSERT_TRUE(r->getStatusCode() == k200OK) << r->getStatusCode();
    std::string location = r->getHeader("location");
    ASSERT_TRUE(location == "") << location;
}

//Create a session without login and later log into it
TEST_F(SessionTest, session2)
{
    auto client = HttpClient::newHttpClient(address);
    client->enableCookies(true);

    auto req = HttpRequest::newHttpRequest();
    req->setMethod(drogon::Get);
    req->setPath("/");

    auto resp = client->sendRequest(req);
    ReqResult& res = resp.first;
    HttpResponsePtr& r = resp.second;
    ASSERT_TRUE(res == ReqResult::Ok) << res;
    ASSERT_TRUE(r->getStatusCode() == k200OK) << r->getStatusCode();
    auto c = r->getCookie("session_id");
    ASSERT_TRUE(c.value() != "");

    drogon::Cookie session_cookie = c;

    Register(client, "User1", "user1@mail.com", "11");

    Login(client, "User1", "11", r);
    std::string access_token = r->getHeader("access_token");
    c = r->getCookie("session_id");
    ASSERT_TRUE(c.value() == session_cookie.value());

    orm::DbClientPtr db = app().getDbClient();
    orm::Result result = db->execSqlSync("select user_id from user_sessions where session_id=$1", c.value());
    ASSERT_TRUE(result.size() != 0);
    auto row = result[0];
    auto user_id = row["user_id"].as<int>();
    ASSERT_TRUE(user_id > 0);

    UnRegister(client, "User1", access_token);
    result = db->execSqlSync("select user_id from user_sessions where session_id=$1", c.value());
    ASSERT_TRUE(result.size() != 0);
    auto unregistered_user_id = result[0]["user_id"].as<int>();
    ASSERT_TRUE(unregistered_user_id == -1);
    result = db->execSqlSync("select 1 from user_sessions where user_id=$1", user_id);
    ASSERT_TRUE(result.size() == 0);
    result = db->execSqlSync("select 1 from users where user_id=$1", user_id);
    ASSERT_TRUE(result.size() == 0);
}

//Path traversal in library document request must be rejected
TEST_F(SessionTest, library_path_traversal)
{
    auto client = HttpClient::newHttpClient(address);
    client->enableCookies(true);

    //valid library document returns the SPA homepage (200)
    {
        auto req = HttpRequest::newHttpRequest();
        req->setMethod(drogon::Get);
        req->setPath("/library/en/Units/Force.yut");

        auto resp = client->sendRequest(req);
        ReqResult& res = resp.first;
        HttpResponsePtr& r = resp.second;
        ASSERT_TRUE(res == ReqResult::Ok) << res;
        ASSERT_TRUE(r->getStatusCode() == k200OK) << r->getStatusCode();
    }

    //path traversal with ".." must return 404
    {
        auto req = HttpRequest::newHttpRequest();
        req->setMethod(drogon::Get);
        req->setPath("/library/../../etc/passwd");

        auto resp = client->sendRequest(req);
        ReqResult& res = resp.first;
        HttpResponsePtr& r = resp.second;
        ASSERT_TRUE(res == ReqResult::Ok) << res;
        ASSERT_TRUE(r->getStatusCode() == k404NotFound) << r->getStatusCode();
    }

    //URL-encoded traversal must also return 404
    {
        auto req = HttpRequest::newHttpRequest();
        req->setMethod(drogon::Get);
        req->setPath("/library/..%2f..%2fetc%2fpasswd");

        auto resp = client->sendRequest(req);
        ReqResult& res = resp.first;
        HttpResponsePtr& r = resp.second;
        ASSERT_TRUE(res == ReqResult::Ok) << res;
        ASSERT_TRUE(r->getStatusCode() == k404NotFound) << r->getStatusCode();
    }
}

//Non-canonical library document urls are permanently redirected to the canonical form
TEST_F(SessionTest, library_canonical_redirect)
{
    auto client = HttpClient::newHttpClient(address);
    client->enableCookies(true);

    auto check =
        [&](const std::string& request_path, HttpStatusCode status, const std::string& location)
        {
            auto req = HttpRequest::newHttpRequest();
            req->setMethod(drogon::Get);
            req->setPath(request_path);

            auto resp = client->sendRequest(req);
            ReqResult& res = resp.first;
            HttpResponsePtr& r = resp.second;
            ASSERT_TRUE(res == ReqResult::Ok) << res;
            ASSERT_TRUE(r->getStatusCode() == status)
                << r->getStatusCode() << " " << r->getHeader("location");
            ASSERT_TRUE(r->getHeader("location") == location)
                << r->getHeader("location") << " " << location;
        };

    //the canonical url returns the page without a redirect
    check("/library/en/Units/Force.yut", k200OK, "");

    //a double slash is redirected to the canonical url
    check("/library/fr//Aide/Calculs/Exemples%20de%20calculs/Nombres%20entiers.yut", k301MovedPermanently,
        "/library/fr/Aide/Calculs/Exemples%20de%20calculs/Nombres%20entiers.yut");

    //a dot segment is redirected to the canonical url
    check("/library/en/./Units/Force.yut", k301MovedPermanently, "/library/en/Units/Force.yut");

    //a backslash separated path is redirected to the canonical url
    check("/library/en\\Units\\Force.yut", k301MovedPermanently, "/library/en/Units/Force.yut");

    //the encoded canonical url of a name with spaces is returned without a redirect
    check("/library/fr/Aide/Calculs/Exemples%20de%20calculs/Nombres%20entiers.yut", k200OK, "");
}

//Path traversal in static file requests must be rejected
TEST_F(SessionTest, static_path_traversal)
{
    auto client = HttpClient::newHttpClient(address);

    auto expect_ok = [&](const std::string& path)
    {
        auto req = HttpRequest::newHttpRequest();
        req->setMethod(drogon::Get);
        req->setPath(path);

        auto resp = client->sendRequest(req);
        ReqResult& res = resp.first;
        HttpResponsePtr& r = resp.second;
        ASSERT_TRUE(res == ReqResult::Ok) << path << ": " << res;
        ASSERT_TRUE(r->getStatusCode() == k200OK) << path << ": " << r->getStatusCode();
    };

    auto expect_not_found = [&](const std::string& path)
    {
        auto req = HttpRequest::newHttpRequest();
        req->setMethod(drogon::Get);
        req->setPath(path);

        auto resp = client->sendRequest(req);
        ReqResult& res = resp.first;
        HttpResponsePtr& r = resp.second;
        ASSERT_TRUE(res == ReqResult::Ok) << path << ": " << res;
        ASSERT_TRUE(r->getStatusCode() == k404NotFound) << path << ": " << r->getStatusCode();
    };

    //valid static files
    expect_ok("/yutovo.png");
    expect_ok("/icons/favicon-16x16.png");
    expect_ok("/images/logical/not.png");

    //path traversal attempts
    expect_not_found("/%2e%2e%2fetc%2fpasswd");
    expect_not_found("/assets/%2e%2e%2f%2e%2e%2fetc%2fpasswd");
    expect_not_found("/icons/%2e%2e%2f%2e%2e%2fetc%2fpasswd");
    expect_not_found("/images/%2e%2e%2f%2e%2e%2fetc%2fpasswd");
    expect_not_found("/downloads/%2e%2e%2f%2e%2e%2fetc%2fpasswd");
}

}
