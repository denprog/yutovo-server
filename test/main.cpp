/*
 * Yutovo Server
 * Copyright (C) 2022-2026 Yutovo developers. All rights reserved.
 * This file is a part of the Yutovo project
 * SPDX-License-Identifier: AGPL-3.0-only
 */

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "mock.h"
#include "../src/controllers/controller_base.h"
#include <filesystem>
#include <fstream>

using namespace std::chrono_literals;
namespace fs = std::filesystem;

int main(int argc, char** argv)
{
	::testing::InitGoogleTest(&argc, argv);
    ::testing::InitGoogleMock(&argc, argv);
	yutovo_server_test::argc = argc;
	yutovo_server_test::argv = argv;

    const char* db_name = std::getenv("DB_NAME");
    const char* db_user = std::getenv("DB_USER");
    const char* db_password = std::getenv("DB_PASSWORD");
    if (!db_name || !db_user || !db_password)
    {
        printf("Enviroment variables not found");
        return 1;
    }

    fs::path test_docroot = "test_docroot";
    fs::remove_all(test_docroot);
    fs::create_directories(test_docroot / "downloads");
    fs::create_directories(test_docroot / "icons");
    fs::create_directories(test_docroot / "images" / "logical");

    {
        std::ofstream f(test_docroot / "index.html");
        f <<
            "<html>"
                "<head>"
                    "<title>Yutovo - visual online math notebook</title>"
                "</head>"
                "<body>"
                    "<div id=q-app></div>"
                "</body>"
            "</html>\n";
    }
    std::ofstream(test_docroot / "yutovo.png").close();
    std::ofstream(test_docroot / "icons" / "favicon-16x16.png").close();
    std::ofstream(test_docroot / "images" / "logical" / "not.png").close();

    {
        Json::Value downloads(Json::arrayValue);

        Json::Value windows;
        windows["system"] = "Windows";
        windows["link"] = "/downloads/yutovo-1.7.1.exe";
        windows["version"] = "1.7.1";
        downloads.append(windows);

        Json::Value linux_item;
        linux_item["system"] = "Linux";
        linux_item["link"] = "https://yutovo.com/yutovo-1.7.1.deb";
        linux_item["version"] = "1.7.1";
        downloads.append(linux_item);

        std::ofstream f(test_docroot / "downloads" / "downloads.json");
        Json::StreamWriterBuilder builder;
        std::unique_ptr<Json::StreamWriter> writer(builder.newStreamWriter());
        writer->write(downloads, &f);
    }

    std::thread app_thread = std::thread(
        [&]()
        {
            const char* test_port = std::getenv("TEST_PORT");
            uint16_t port = test_port ? (uint16_t)std::stoi(test_port) : 9001;
            drogon::orm::PostgresConfig db_config{};
            db_config.host = DB_HOST;
            db_config.port = DB_PORT;
            db_config.databaseName = db_name;
            db_config.username = db_user;
            db_config.password = db_password;
            db_config.connectionNumber = 1;
            db_config.name = "default";
            db_config.isFast = false;
            db_config.characterSet = "";
            db_config.timeout = DB_TIMEOUT;
            db_config.autoBatch = false;

            drogon::app().addDbClient(db_config).addListener("127.0.0.1", port).loadConfigFile("config.json");
            std::string doc_root = fs::absolute(test_docroot).string();
            if (!doc_root.empty() && doc_root.back() != '/')
                doc_root += '/';
            drogon::app().setDocumentRoot(doc_root);
            drogon::app().enableSession();
            drogon::app().setThreadNum(1);
            yutovo_server::ControllerBase::SetCustomErrorHandler();
            drogon::app().run();
        });
    
	while (!drogon::app().isRunning())
    {
        std::this_thread::sleep_for(10ms);
    }

	int r = RUN_ALL_TESTS();

    fs::remove_all(test_docroot);

    drogon::app().getLoop()->queueInLoop(
        []()
        {
            drogon::app().quit();
        });
    app_thread.join();

	return r;
}
