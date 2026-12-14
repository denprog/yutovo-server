# Yutovo project
Yutovo is a visual math notebook.

Yutovo server provides data for the [Yutovo web site](https://github.com/denprog/yutovo-web). It is based on [drogon](https://github.com/drogonframework/drogon/) and uses Postgresql database store user info and their documents.

## Building for Ubuntu

Install [drogon](https://github.com/drogonframework/drogon/wiki/ENG-02-Installation), [jwt-cpp](https://github.com/Thalhammer/jwt-cpp).

Install the dependencies:

```
sudo update && sudo apt install -y build-essential cmake pkg-config libboost-iostreams1.83-dev libssl-dev libjsoncpp-dev uuid-dev zlib1g-dev libpq-dev libsqlite3-dev libbrotli-dev libgtest-dev libgmock-dev libjpeg-turbo8-dev cimg-dev
```

Set the variable:
```
export YUTOVO_DEPLOY=~/yutovo/deploy
```
Clone the project in the yutovo dir (select another branch if you want):

```
cd yutovo
git clone -b develop https://github.com/denprog/yutovo-server.git
```
Create the build directories and build the debug version. The `TEST` parameter is
**mandatory**: `cmake` refuses to configure without an explicit `-DTEST=ON` or
`-DTEST=OFF`, so no build silently picks an insecure default:

```
mkdir -p build/debug
cd build/debug
cmake -DCMAKE_BUILD_TYPE=Debug -DTEST=ON ../..
make -sj && make install
```

For a production build, disable the `TEST` option so that captcha verification is
compiled in, cookies get the `Secure` attribute, and the test-only `/auth/set-params`
endpoint is removed:

```
mkdir -p build/prod
cd build/prod
cmake -DCMAKE_BUILD_TYPE=Debug -DTEST=OFF ../..
make -sj && make install
```

The `TEST=ON` build is meant for development and Playwright testing of the web
frontend: captcha and email-code checks are skipped, matching the frontend test build
(`YUTOVO_PRODUCTION=false quasar build`, see the yutovo-web README). **Never deploy a
`TEST=ON` build publicly** — CMake prints a warning about this at configure time.

Add a `yutovo-server.env` file with your credentials in the `../keys` folder (outside the repo; `../../../keys/yutovo-server.env` relative to the `build/*` directories):

```
DB_NAME=yutovo
DB_USER=yutovo
DB_PASSWORD=your_db_password
EMAIL_PASSWORD=your_email_password
```

The `config.json` file is not tracked by git: the `library_path`, `solver_address`, `email_server`
and `email_name` parameters (and the `document_root` and `ssl` paths) are individual. On the first
`cmake` configure it is created from `config.json.sample` — fill in your own values. `make install`
never overwrites an already installed `deploy/bin/config.json`, so an updated config on the server
survives reinstalls.

Run the server:

```
env $(grep -v '^#' ../../../keys/yutovo-server.env | xargs) ./src/yutovo-serverd
```

Run the tests:

The tests start their own in-process Drogon instance, so **you do not need to start the server beforehand**. Make sure port `9001` is free, then run:

```bash
env $(grep -v '^#' ../../../keys/yutovo-server.env | xargs) ./test/yutovo-server_tests
```

The listener and database client are configured programmatically in `test/main.cpp`; you do not need to edit `config.json`.

To run a single test:

```bash
env $(grep -v '^#' ../../../keys/yutovo-server.env | xargs) ./test/yutovo-server_tests --gtest_filter=AuthTest.register1
```
