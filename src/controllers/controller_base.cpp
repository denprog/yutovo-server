/*
 * Yutovo Server
 * Copyright (C) 2022-2026 Yutovo developers. All rights reserved.
 * This file is a part of the Yutovo project
 * SPDX-License-Identifier: AGPL-3.0-only
 */

#include "controller_base.h"
#include "utils.h"
#include <jwt-cpp/jwt.h>
#include <drogon/plugins/RealIpResolver.h>
#include <fstream>
#include <system_error>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <openssl/md5.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <stdexcept>
#include <vector>
#include <cstdio>
#include <cctype>

namespace yutovo_server
{

//LoginFilter

LoginFilter::LoginFilter()
{
    std::ifstream key_file("yutovo_service.key");
    if (!key_file.is_open())
        throw std::system_error(ENOENT, std::generic_category(), "Key file not open");
    
    std::stringstream ss;
    ss << key_file.rdbuf();
    private_key = ss.str();
}

void LoginFilter::doFilter(const HttpRequestPtr& req, FilterCallback&& not_valid_callback, FilterChainCallback&& valid_callback)
{
    std::string session_id = req->getCookie("session_id");
    if (!session_id.empty() && !IsGuid(session_id))
    {
        GetLogger(session_id)->Error("LoginFilter SessionId error: {}", session_id);
        auto resp = HttpResponse::newHttpResponse();
        resp->setStatusCode(k403Forbidden);
        not_valid_callback(resp);
        return;
    }

    SessionPtr session = req->session();
    if (session_id.empty())
        session_id = session->get<std::string>("session_id");
    GetLogger(session_id)->Debug("doFilter {}", req->path());
    std::string access_token = req->getHeader("access_token");
    HttpResponsePtr resp;

    try
    {
        auto decoded = jwt::decode(access_token);
        auto verifier = jwt::verify().allow_algorithm(jwt::algorithm::rs256("", private_key, "", "")).with_issuer("auth0");
        verifier.verify(decoded);

        auto login = decoded.get_payload_claim("login").to_json().to_str();
        if (login != session->get<std::string>("login"))
        {
            GetLogger(session_id)->Error("Unauthorized: {}", login);
            auto resp = HttpResponse::newHttpResponse();
            resp->setStatusCode(k401Unauthorized);
            not_valid_callback(resp);
            return;
        }

        valid_callback();
        return;
    }
    catch (std::invalid_argument& ex)
    {
        GetLogger(session_id)->Error("Wrong access token: {}", ex.what());
        resp = HttpResponse::newHttpResponse();
        resp->setStatusCode(k400BadRequest);
    }
    catch (jwt::error::claim_not_present_exception& ex)
    {
        GetLogger(session_id)->Error("Wrong access token: {}", ex.what());
        resp = HttpResponse::newHttpResponse();
        resp->setStatusCode(k400BadRequest);
    }
    catch (jwt::error::token_verification_exception& ex)
    {
        GetLogger(session_id)->Error("Wrong access token: {}", ex.what());
        resp = HttpResponse::newHttpResponse();
        resp->setStatusCode(k403Forbidden);
    }
    catch (...)
    {
        GetLogger(session_id)->Error("Wrong access token");
        resp = HttpResponse::newHttpResponse();
        resp->setStatusCode(k405MethodNotAllowed);
    }

    not_valid_callback(resp);
}

//ControllerBase

ControllerBase::ControllerBase()
{
    std::ifstream key_file("yutovo_service.key");
    if (!key_file.is_open())
        throw std::system_error(ENOENT, std::generic_category(), "Pirvate key file not open");
    
    std::stringstream ss;
    ss << key_file.rdbuf();
    private_key = ss.str();

    std::ifstream public_key_file("yutovo_service.pub");
    if (!public_key_file.is_open())
        throw std::system_error(ENOENT, std::generic_category(), "Public key file not open");
    
    ss.str("");
    ss << public_key_file.rdbuf();
    public_key = ss.str();

    const Json::Value& v = app().getCustomConfig();
    session_expires = v.get("session_expire_timeout", 86400).asInt();

    library_path = v.get("library_path", "").asString();
    if (library_path.empty())
        throw std::system_error(ENOTDIR, std::generic_category(), "Library path not defined");
}

void ControllerBase::SendOk(std::function<void (const HttpResponsePtr &)>& callback)
{
    auto resp = HttpResponse::newHttpResponse();
    resp->setStatusCode(k200OK);
    resp->setContentTypeCode(CT_TEXT_PLAIN);
    callback(resp);
}

void ControllerBase::SendOk(std::function<void (const HttpResponsePtr &)>& callback, const std::string& document_id, const std::string& session_id)
{
    Json::Value r;
    r["document_id"] = document_id;
    auto resp = HttpResponse::newHttpJsonResponse(r);
    resp->setStatusCode(k200OK);
    LogJson(GetLogger(session_id), r);
    callback(resp);
}

void ControllerBase::SendOkDocumentName(std::function<void (const HttpResponsePtr &)>& callback, const std::string& document_id, const std::string& session_id, 
    const std::string& name)
{
    Json::Value r;
    r["document_id"] = document_id;
    r["name"] = name;
    auto resp = HttpResponse::newHttpJsonResponse(r);
    resp->setStatusCode(k200OK);
    LogJson(GetLogger(session_id), r);
    callback(resp);
}

void ControllerBase::SendOkTokens(std::function<void (const HttpResponsePtr &)>& callback, const std::string& login, const std::string& access_uuid, 
    const std::string& refresh_uuid, const std::string& session_id, trantor::Date access_expires, trantor::Date refresh_expires, 
    trantor::Date session_expires, const std::string document_id, const std::string name, const std::string language, const std::string settings)
{
    auto access_token = jwt::create().
        set_issuer("auth0").
        set_type("JWT").
        set_id("yutovo-server").
        set_issued_at(std::chrono::system_clock::now()).
        set_expires_at(std::chrono::system_clock::from_time_t(access_expires.secondsSinceEpoch())).
        set_payload_claim("access_uuid", jwt::claim(std::string(access_uuid))).
        set_payload_claim("login", jwt::claim(login)).
        sign(jwt::algorithm::rs256(public_key, private_key, "", ""));

    auto refresh_token = jwt::create().
        set_issuer("auth0").
        set_type("JWT").
        set_id("yutovo-server").
        set_issued_at(std::chrono::system_clock::now()).
        set_expires_at(std::chrono::system_clock::from_time_t(refresh_expires.secondsSinceEpoch())).
        set_payload_claim("refresh_uuid", jwt::claim(std::string(refresh_uuid))).
        set_payload_claim("login", jwt::claim(login)).
        sign(jwt::algorithm::rs256(public_key, private_key, "", ""));

    Json::Value r;
    if (document_id != "-1")
        r["document_id"] = document_id;
    r["name"] = name;
    r["language"] = language;
    r["settings"] = settings;
    HttpResponsePtr resp = HttpResponse::newHttpJsonResponse(r);
    resp->setStatusCode(k200OK);

    drogon::Cookie refresh_cookie("refresh_token", refresh_token);
    refresh_cookie.setHttpOnly(true);
    refresh_cookie.setPath("/");
    refresh_cookie.setExpiresDate(refresh_expires);
#ifdef TEST
    refresh_cookie.setSecure(false);
#else
    refresh_cookie.setSecure(true);
#endif
    refresh_cookie.setSameSite(Cookie::SameSite::kStrict);
    resp->addCookie(refresh_cookie);

    if (!session_id.empty())
    {
        drogon::Cookie session_cookie("session_id", session_id);
        session_cookie.setHttpOnly(true);
        session_cookie.setPath("/");
        session_cookie.setExpiresDate(session_expires);
#ifdef TEST
        session_cookie.setSecure(false);
#else
        session_cookie.setSecure(true);
#endif
        session_cookie.setSameSite(Cookie::SameSite::kStrict);
        resp->addCookie(session_cookie);
    }

    resp->addHeader("access_token", access_token);
    callback(resp);
}

void ControllerBase::SendJson(std::function<void (const HttpResponsePtr &)>& callback, const Json::Value& json)
{
    auto resp = HttpResponse::newHttpJsonResponse(json);
    resp->setStatusCode(k200OK);
    callback(resp);
}

void ControllerBase::SendJson(std::function<void (const HttpResponsePtr &)>& callback, const std::string& json, const std::string& session_id)
{
    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(json.c_str(), root))
    {
        SendError(k500InternalServerError, "Json error", session_id, callback);
        return;
    }
    SendJson(callback, root);
}

void ControllerBase::SendFile(const HttpRequestPtr& req, std::function<void (const HttpResponsePtr &)>& callback, const fs::path& path)
{
    std::string session_id;
    if (!GetSessionId(req, callback, session_id))
        return;
    auto if_modified = req->getHeader("if-modified-since");
    if (!if_modified.empty())
    {
        std::tm t = {};
        std::istringstream ss(if_modified);
        ss >> std::get_time(&t, "%a, %d %b %Y %H:%M:%S GMT");
        if (!ss.fail())
        {
            std::time_t client_time = timegm(&t);
            std::filesystem::file_time_type ftime = std::filesystem::last_write_time(path);
            time_t t = std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(ftime - 
                fs::file_time_type::clock::now() + std::chrono::system_clock::now()));
            if (client_time >= t)
            {
                GetLogger(session_id)->Debug("File not changed: path={}", path.string());
                auto resp = HttpResponse::newHttpResponse();
                resp->setStatusCode(k304NotModified);
                callback(resp);
                return;
            }
        }        
    }

    auto resp = HttpResponse::newFileResponse(path.c_str());
    if (resp->getStatusCode() == k200OK)
    {
        std::filesystem::file_time_type ftime = std::filesystem::last_write_time(path);
        time_t t = std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(ftime - 
            fs::file_time_type::clock::now() + std::chrono::system_clock::now()));
        trantor::Date mdate(t * 1000000);
        std::string last_modified = drogon::utils::getHttpFullDate(mdate);
        resp->addHeader("Last-Modified", last_modified);
        GetLogger(session_id)->Debug("Sending file: path={}", path.string());
    }
    else
        GetLogger(session_id)->Error("Sending file error: path={}", path.string());
    SetSessionCookie(session_id, resp);
    callback(resp);
}

void ControllerBase::SendCaptcha(std::function<void (const HttpResponsePtr &)>& callback, const cimg_library::CImg<unsigned char>& image)
{
    unsigned buf_size = 1024 * 1024;
    std::unique_ptr<JOCTET> buffer(new JOCTET[buf_size]);
    image.save_jpeg_buffer(buffer.get(), buf_size, 60);

    //convert the picture to base64
    std::string image_base64;
    int val = 0, valb = -6;
    unsigned char* buf = buffer.get();
    for (size_t i = 0; i < buf_size; ++i)
    {
        unsigned char c = buf[i];
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0)
        {
            image_base64.push_back(base[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6)
        image_base64.push_back(base[((val << 8) >> (valb + 8)) & 0x3F]);
    while (image_base64.size() % 4)
        image_base64.push_back('=');

    Json::Value r;
    r["captcha"] = image_base64;
    auto resp = HttpResponse::newHttpJsonResponse(r);
    resp->setStatusCode(k200OK);
    callback(resp);
}

void ControllerBase::SendError(const HttpStatusCode status_code, const char* description, const std::string& session_id, 
    std::function<void (const HttpResponsePtr &)>& callback)
{
    Json::Value r;
    r["error"] = description;
    auto resp = HttpResponse::newHttpJsonResponse(r);
    resp->setStatusCode(status_code);
    callback(resp);
    GetLogger(session_id)->Error("{}: {}", (int)status_code, description);
}

//Catch the framework-level errors for the paths that no controller matches and log them for the fail2ban filter
void ControllerBase::SetCustomErrorHandler()
{
    drogon::app().setCustomErrorHandler(
        [](HttpStatusCode code, const HttpRequestPtr& req) -> HttpResponsePtr
        {
            if (code == k404NotFound)
            {
                GetLogger("")->Error("Path not found: {}, ip={}, User-Agent={}", req->path(),
                    drogon::plugin::RealIpResolver::GetRealAddr(req).toIp(), req->getHeader("User-Agent"));
                Json::Value r;
                r["error"] = "Path not found";
                auto resp = HttpResponse::newHttpJsonResponse(r);
                resp->setStatusCode(k404NotFound);
                return resp;
            }
            auto resp = HttpResponse::newHttpResponse();
            resp->setStatusCode(code);
            return resp;
        });
}

bool ControllerBase::ParseRefreshToken(const std::string& refresh_token, std::string& refresh_uuid, std::string& login, const std::string& session_id, 
    std::function<void (const HttpResponsePtr &)>& callback)
{
    try
    {
        auto decoded = jwt::decode(refresh_token);
        auto verifier = jwt::verify().allow_algorithm(jwt::algorithm::rs256(public_key, private_key, "", "")).with_issuer("auth0");
        verifier.verify(decoded);
        refresh_uuid = decoded.get_payload_claim("refresh_uuid").to_json().to_str();
        login = decoded.get_payload_claim("login").to_json().to_str();
    }
    catch (std::invalid_argument& ex)
    {
        SendError(k400BadRequest, ex.what(), session_id, callback);
        return false;
    }
    catch (jwt::error::claim_not_present_exception& ex)
    {
        SendError(k400BadRequest, ex.what(), session_id, callback);
        return false;
    }
    catch (jwt::error::token_verification_exception& ex)
    {
        SendError(k401Unauthorized, ex.what(), session_id, callback);
        return false;
    }

    return true;
}

bool ControllerBase::ParseId(const std::string& id_str, std::vector<int>& id)
{
    std::stringstream s(id_str);
    while (s.good())
    {
        std::string substr;
        getline(s, substr, ',');
        try
        {
            size_t pos = 0;
            int value = std::stoi(substr, &pos);
            if (pos != substr.size() || value < 0)
                return false;
            id.push_back(value);
        }
        catch (std::exception const& ex)
        {
            return false;
        }
    }
    return true;
}

void ControllerBase::SetSessionCookie(const std::string& session_id, HttpResponsePtr resp)
{
    drogon::Cookie session_cookie("session_id", session_id);
    session_cookie.setHttpOnly(true);
    session_cookie.setPath("/");
    session_cookie.setExpiresDate(trantor::Date::now().after(session_expires));
    session_cookie.setSecure(true);
    session_cookie.setSameSite(Cookie::SameSite::kStrict);
    resp->addCookie(session_cookie);
}

void ControllerBase::SetDocumentCookie(const std::string& document_id, const std::string& session_id, HttpResponsePtr resp)
{
    GetLogger(session_id)->Info("SetDocumentCookie document_id={}", document_id);
    drogon::Cookie document_cookie("document_id", document_id);
    document_cookie.setHttpOnly(false);
    document_cookie.setPath("/");
    document_cookie.setExpiresDate(trantor::Date::now().after(session_expires));
    document_cookie.setSecure(true);
    document_cookie.setSameSite(Cookie::SameSite::kStrict);
    resp->addCookie(document_cookie);
}

void ControllerBase::SetSessionDocument(const SessionPtr& session, const std::string& document_id)
{
    session->erase("document_id");
    session->insert("document_id", document_id);
}

bool ControllerBase::AddSession(const std::string& document_id, std::string& session_id)
{
    session_id = std::string(boost::uuids::to_string(boost::uuids::random_generator()()));
    GetLogger("")->Info("AddSession document_id={}, session_id={}", document_id, session_id);

    orm::DbClientPtr db = app().getDbClient();
    trantor::Date session_expires_date = trantor::Date::now().after(session_expires);
    auto result = db->execSqlSync("insert into user_sessions (session_id, expire_time, document_id) values ($1, $2, $3)", session_id, 
        session_expires_date.secondsSinceEpoch(), document_id);
    if (result.affectedRows() == 0)
        return false;
    return true;
}

bool ControllerBase::AddDocument(const HttpRequestPtr& req, const std::string& user_id, std::string& document_id, std::string& name, int language, 
    std::function<void (const HttpResponsePtr &)>& callback)
{
    SessionPtr session = req->session();
    std::string session_id = session->get<std::string>("session_id");
    if (session_id.empty())
        return false;

    //check count of files
    orm::DbClientPtr db = app().getDbClient();
    int max_files = session->get<int>("max_files");
    orm::Result result = db->execSqlSync("select count(*) from user_documents where user_id=$1", user_id);
    if (result.size() == 0)
    {
        GetLogger(session_id)->Error("Database error: Error getting count of documents");
        SendError(k500InternalServerError, "Error inserting a document", session_id, callback);
        return false;
    }

    if (result[0]["count"].as<int>() >= max_files)
    {
        GetLogger(session_id)->Error("Max files count exceed");
        SendError(k403Forbidden, "Max files count exceed", session_id, callback);
        return false;
    }

    if (name.empty())
    {
        //create a unique name
        int num = 0;
        result = db->execSqlSync("select name from user_documents where user_id=$1 and (lower(name) LIKE 'document_%')", user_id);
        for (int i = 0; i < result.size(); ++i)
        {
            auto row = result[i];
            std::string n = row["name"].as<std::string>();
            n = n.substr(9);
            try
            {
                int num_ = std::stoi(n);
                if (num_ > num)
                    num = num_;
            }
            catch (std::exception& ex)
            {
            }
        }
        name = "document_" + std::to_string(num + 1);
    }

    if (language != 0)
    {
        auto _empty_document = empty_document;
        _empty_document.insert(1, "\"config\":{\"language\":" + std::to_string(language) + "},");
        result = db->execSqlSync("insert into user_documents (user_id, name, document) values ($1, $2, $3) returning document_id", 
            user_id, name, _empty_document);
    }
    else
    {
        result = db->execSqlSync("insert into user_documents (user_id, name, document) values ($1, $2, $3) returning document_id", 
            user_id, name, empty_document);
    }
    if (result.affectedRows() == 0)
    {
        GetLogger(session_id)->Error("Database error: Error inserting a document");
        SendError(k500InternalServerError, "Error inserting a document", session_id, callback);
        return false;
    }

    auto row = result[0];
    document_id = row["document_id"].as<std::string>();
    db->execSqlSync("update users set document_id=$1 where user_id=$2", document_id, user_id);
    GetLogger(session_id)->Info("Document added document_id={}, name={}", document_id, name);
    return true;
}

int ControllerBase::GetFirstEmptyDocument(const std::string& user_id)
{
    Json::Value doc;
    Json::Reader reader;
    orm::DbClientPtr db = app().getDbClient();
    orm::Result result = db->execSqlSync("select document_id, document from user_documents where user_id=$1", user_id);
    for (int i = 0; i < result.size(); ++i)
    {
        auto row = result[i];
        auto d = row["document"].as<std::string>();
        if (!reader.parse(d, doc))
            continue;
        if (!doc.isObject() || !doc.isMember("text"))
            continue;
        Json::Value& text = doc["text"];
        try
        {
            auto& el = text["elements"][0]["elements"][0]["elements"][0];
            auto s = JsonToString(el);
            if (el["elements"] == "" || (el["elements"].size() == 1 && el["elements"][0]["elements"].size() == 1 && 
                el["elements"][0]["elements"][0]["elements"].size() == 1 && el["elements"][0]["elements"][0]["elements"][0]["elements"] == ""))
            {
                return (int)row["document_id"].as<int>();
            }
        }
        catch (Json::Exception& ex)
        {
            continue;
        }
    }
    return -1;
}

std::string ControllerBase::Base64Encode(const unsigned char* data, size_t len)
{
    std::string out;
    out.resize(4 * ((len + 2) / 3));
    int encoded = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(&out[0]), data, static_cast<int>(len));
    if (encoded < 0)
        throw std::runtime_error("Base64 encoding failed");
    out.resize(static_cast<size_t>(encoded));
    return out;
}

std::vector<unsigned char> ControllerBase::Base64Decode(const std::string& in)
{
    if (in.empty())
        return {};
    std::vector<unsigned char> out;
    out.resize(in.size());
    int decoded = EVP_DecodeBlock(out.data(), reinterpret_cast<const unsigned char*>(in.data()), static_cast<int>(in.size()));
    if (decoded < 0)
        return {};
    //EVP_DecodeBlock adds padding zeros; strip only the padding characters
    int padding = 0;
    if (in[in.size() - 1] == '=')
        ++padding;
    if (in.size() > 1 && in[in.size() - 2] == '=')
        ++padding;
    decoded -= padding;
    if (decoded < 0)
        decoded = 0;
    out.resize(static_cast<size_t>(decoded));
    return out;
}

std::string ControllerBase::BytesToHex(const unsigned char* data, size_t len)
{
    std::string out(len * 2, '0');
    for (size_t i = 0; i < len; ++i)
        snprintf(&out[i * 2], 3, "%02x", data[i]);
    return out;
}

bool ControllerBase::IsHexString(const std::string& s)
{
    for (char c : s)
    {
        if (!std::isxdigit(static_cast<unsigned char>(c)))
            return false;
    }
    return true;
}

std::string ControllerBase::GetMd5Hash(const std::string& str, const std::string& salt)
{
    unsigned char hash[MD5_DIGEST_LENGTH];
    std::string s = str + salt;
    MD5(reinterpret_cast<const unsigned char*>(s.c_str()), s.size(), hash);
    return BytesToHex(hash, MD5_DIGEST_LENGTH);
}

std::string ControllerBase::HashPassword(const std::string& password)
{
    unsigned char salt[salt_bytes];
    if (RAND_bytes(salt, sizeof(salt)) != 1)
        throw std::runtime_error("Failed to generate random salt");

    unsigned char hash[hash_bytes];
    if (PKCS5_PBKDF2_HMAC(password.c_str(), static_cast<int>(password.size()), salt, sizeof(salt), pbkdf_iterations, EVP_sha256(), sizeof(hash), hash) != 1)
        throw std::runtime_error("PBKDF2 failed");

    return "$pbkdf2-sha256$" + std::to_string(pbkdf_iterations) + "$" + Base64Encode(salt, sizeof(salt)) + "$" + Base64Encode(hash, sizeof(hash));
}

bool ControllerBase::VerifyPassword(const std::string& password, const std::string& stored_hash, std::string* new_hash)
{
    if (stored_hash.empty())
        return false;

    //password format: $pbkdf2-sha256$<iterations>$<salt_b64>$<hash_b64>
    if (stored_hash.rfind("$pbkdf2-sha256$", 0) == 0)
    {
        std::vector<std::string> parts;
        std::string current;
        for (size_t i = 1; i < stored_hash.size(); ++i)
        {
            if (stored_hash[i] == '$')
            {
                parts.push_back(current);
                current.clear();
            }
            else
            {
                current.push_back(stored_hash[i]);
            }
        }
        
        parts.push_back(current);
        if (parts.size() != 4 || parts[0] != "pbkdf2-sha256")
            return false;

        int iterations = 0;
        try
        {
            iterations = std::stoi(parts[1]);
        }
        catch (...)
        {
            return false;
        }

        std::vector<unsigned char> salt = Base64Decode(parts[2]);
        std::vector<unsigned char> expected_hash = Base64Decode(parts[3]);
        if (salt.size() != salt_bytes || expected_hash.size() != hash_bytes)
            return false;

        unsigned char hash[hash_bytes];
        if (PKCS5_PBKDF2_HMAC(password.c_str(), static_cast<int>(password.size()), salt.data(), static_cast<int>(salt.size()), iterations,
            EVP_sha256(), sizeof(hash), hash) != 1)
            return false;

        return CRYPTO_memcmp(hash, expected_hash.data(), sizeof(hash)) == 0;
    }

    //legacy MD5 format: 32 hex chars of salt followed by 32 hex chars of MD5 hash
    if (stored_hash.size() == 64 && IsHexString(stored_hash))
    {
        std::string salt = stored_hash.substr(0, 32);
        std::string h = GetMd5Hash(password, salt);
        if (salt + h == stored_hash)
        {
            //migrate to the new secure format on successful authentication
            if (new_hash)
                *new_hash = HashPassword(password);
            return true;
        }
    }

    return false;
}

bool ControllerBase::GetSessionId(const HttpRequestPtr& req, std::function<void (const HttpResponsePtr &)>& callback, std::string& session_id)
{
    SessionPtr session = req->session();
    session_id = session->get<std::string>("session_id");
    if (!session_id.empty())
        return true;

    session_id = req->getCookie("session_id");
    if (session_id.empty())
    {
        if (!AddSession("-1", session_id))
        {
            GetLogger(session_id)->Error("Database error: Error inserting a session");
            SendError(k500InternalServerError, "Error inserting a session", session_id, callback);
            return false;
        }
        session->insert("session_id", session_id);
        return true;
    }

    //check the SessionId is valid
    if (!IsGuid(session_id))
    {
        GetLogger("")->Error("SessionId error: {}", session_id);
        SendError(k403Forbidden, "SessionId error", session_id, callback);
        return false;
    }
    return true;
}

bool ControllerBase::VerifyEmailCode(const SessionPtr& session, const std::string& email_code)
{
    const std::string stored = session->get<std::string>("email_code");
    const int64_t sent_time = session->get<int64_t>("email_code_time");
    const int64_t age_seconds = sent_time == 0 ? -1 : trantor::Date::now().secondsSinceEpoch() - sent_time;
    const int failed_attempts = session->get<int>("email_code_attempts");

    switch (MailUtils::Check(stored, email_code, failed_attempts, age_seconds))
    {
    case MailUtils::Verdict::kAccepted:
        //the code is one-time, it is consumed by a successful verification
        EraseEmailCode(session);
        return true;
    case MailUtils::Verdict::kRejected:
        session->modify<int>("email_code_attempts", 
            [](int& attempts)
            {
                attempts++;
            });
        return false;
    case MailUtils::Verdict::kInvalidated:
        EraseEmailCode(session);
        return false;
    }
    return false;
}

void ControllerBase::EraseEmailCode(const SessionPtr& session)
{
    session->erase("email_code");
    session->erase("email_code_time");
    session->erase("email_code_attempts");
}

void ControllerBase::LogJson(yutovo::Logger* logger, const Json::Value& value)
{
    Json::FastWriter fastWriter;
    std::string output = fastWriter.write(value);
    if (!output.empty() && output[output.size() - 1] == '\n')
        output.pop_back();
    logger->Info("{}", output);
}

std::string ControllerBase::JsonToString(Json::Value& value)
{
    Json::FastWriter fastWriter;
    return fastWriter.write(value);
}

std::string ControllerBase::HtmlEscape(const std::string& value)
{
    std::string result;
    result.reserve(value.size());
    for (char c : value)
    {
        switch (c)
        {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '"':
            result += "&quot;";
            break;
        case '\'':
            result += "&#39;";
            break;
        default:
            result += c;
            break;
        }
    }
    return result;
}

std::string ControllerBase::WrapBase64(const std::string& base64)
{
    std::string result;
    const size_t line_length = 76;
    for (size_t i = 0; i < base64.size(); i += line_length)
    {
        if (i > 0)
            result += "\r\n";
        result += base64.substr(i, line_length);
    }
    return result;
}

size_t ControllerBase::EmailPayload(char* ptr, size_t size, size_t nmemb, void* userp)
{
    auto* ctx = static_cast<EmailReadContext*>(userp);
    size_t room = size * nmemb;
    if (room == 0 || !ctx || !ctx->message)
        return 0;
    const char* data = ctx->message->c_str() + ctx->offset;
    size_t len = strlen(data);
    if (len > room)
        len = room;
    memcpy(ptr, data, len);
    ctx->offset += len;
    return len;
}

CURLcode ControllerBase::SendEmail(const std::string& from, const std::string& to, const std::string& subject, const std::string& message_html,
    const std::vector<EmailAttachment>& attachments)
{
    //only validated addresses reach the SMTP commands and the headers
    if (!MailUtils::IsEmail(from) || !MailUtils::IsEmail(to))
        return CURLE_BAD_FUNCTION_ARGUMENT;

    CURL* curl = curl_easy_init();
    if (!curl)
        return CURLE_FAILED_INIT;

    const char* email_password = std::getenv("EMAIL_PASSWORD");
    if (!email_password)
        return CURLE_FAILED_INIT;

    const Json::Value& v = app().getCustomConfig();
    std::string email_server = v.get("email_server", "").asString();

    curl_slist* recipients = curl_slist_append(nullptr, to.c_str());

    curl_easy_setopt(curl, CURLOPT_USERNAME, from.c_str());
    curl_easy_setopt(curl, CURLOPT_PASSWORD, email_password);
    curl_easy_setopt(curl, CURLOPT_URL, email_server.c_str());
    curl_easy_setopt(curl, CURLOPT_USE_SSL, (long)CURLUSESSL_ALL);
    curl_easy_setopt(curl, CURLOPT_MAIL_FROM, from.c_str());
    curl_easy_setopt(curl, CURLOPT_MAIL_RCPT, recipients);

    //random boundaries so that the body cannot forge MIME parts
    unsigned char random_bytes[8];
    if (RAND_bytes(random_bytes, sizeof(random_bytes)) != 1)
        return CURLE_FAILED_INIT;
    static const char hex[] = "0123456789ABCDEF";
    std::string random_hex;
    for (unsigned char b : random_bytes)
    {
        random_hex += hex[b >> 4];
        random_hex += hex[b & 0x0F];
    }
    std::string boundary = "----Yutovo_" + random_hex;
    std::string alt_boundary = "----YutovoAlt_" + random_hex;

    std::string encoded_subject = MailUtils::EncodeSubject(subject);

    std::string email_message;
    email_message += "From: " + from + "\r\n";
    email_message += "To: " + to + "\r\n";
    email_message += "Subject: " + encoded_subject + "\r\n";
    email_message += "Date: " + MailUtils::FormatRfc5322Date() + "\r\n";
    email_message += "Message-ID: " + MailUtils::GenerateMessageId(from) + "\r\n";
    email_message += "MIME-Version: 1.0\r\n";
    email_message += "Content-Type: multipart/mixed; boundary=\"" + boundary + "\"\r\n";
    email_message += "\r\n";
    email_message += "--" + boundary + "\r\n";
    email_message += "Content-Type: multipart/alternative; boundary=\"" + alt_boundary + "\"\r\n";
    email_message += "\r\n";
    email_message += "--" + alt_boundary + "\r\n";
    email_message += "Content-Type: text/html; charset=utf-8\r\n";
    email_message += "Content-Transfer-Encoding: quoted-printable\r\n";
    email_message += "\r\n";
    email_message += MailUtils::QuotedPrintableEncode(message_html) + "\r\n";
    email_message += "\r\n";
    email_message += "--" + alt_boundary + "--\r\n";

    for (const auto& at : attachments)
    {
        //header values must not break the MIME structure
        std::string filename = MailUtils::StripHeaderNewlines(at.filename);
        std::string content_type = MailUtils::StripHeaderNewlines(at.content_type);
        auto escape_quotes = [](std::string value)
        {
            std::string result;
            result.reserve(value.size());
            for (char c : value)
            {
                if (c == '"' || c == '\\')
                    result += '\\';
                result += c;
            }
            return result;
        };
        filename = escape_quotes(filename);

        email_message += "\r\n";
        email_message += "--" + boundary + "\r\n";
        email_message += "Content-Type: " + content_type + "; name=\"" + filename + "\"\r\n";
        email_message += "Content-Disposition: attachment; filename=\"" + filename + "\"\r\n";
        email_message += "Content-Transfer-Encoding: base64\r\n";
        email_message += "\r\n";
        email_message += WrapBase64(at.data) + "\r\n";
    }

    email_message += "\r\n";
    email_message += "--" + boundary + "--\r\n";

    EmailReadContext context{&email_message, 0};
    curl_easy_setopt(curl, CURLOPT_READFUNCTION, EmailPayload);
    curl_easy_setopt(curl, CURLOPT_READDATA, &context);
    curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15);

    CURLcode r = curl_easy_perform(curl);
    curl_slist_free_all(recipients);
    curl_easy_cleanup(curl);
    return r;
}

}
