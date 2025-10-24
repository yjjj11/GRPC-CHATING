#include <grpcpp/grpcpp.h>
#include <iostream>
#include <vector>
#include <memory>
#include <string>
#include "./DatabaseConnectionPool/ConnectionPool.h"
#include "./DatabaseConnectionPool/MysqlConn.h"
#include "auth.grpc.pb.h"
#include <uuid/uuid.h>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <mutex>  // 线程安全时间函数

// 线程安全的时间格式化工具
std::string format_time(const std::time_t& time) {
    static std::mutex time_mutex;
    std::lock_guard<std::mutex> lock(time_mutex);
    std::tm tm;
#ifdef _WIN32
    localtime_s(&tm, &time);  // Windows线程安全版本
#else
    localtime_r(&time, &tm);  // Linux/macOS线程安全版本
#endif
    std::stringstream ss;
    ss << std::put_time(&tm, "%Y%m%d%H%M%S");
    return ss.str();
}

// 生成唯一Token（UUID+时间戳）
std::string generate_token() {
    uuid_t uuid;
    uuid_generate(uuid);
    char uuid_str[37];
    uuid_unparse(uuid, uuid_str);

    auto now = std::chrono::system_clock::now();
    std::time_t now_time = std::chrono::system_clock::to_time_t(now);
    return std::string(uuid_str) + "_" + format_time(now_time);
}

// 计算Token过期时间（当前时间+2小时）
std::string calculate_expire_time() {
    auto now = std::chrono::system_clock::now();
    auto expire = now + std::chrono::hours(2);
    std::time_t expire_time = std::chrono::system_clock::to_time_t(expire);
    
    static std::mutex expire_mutex;
    std::lock_guard<std::mutex> lock(expire_mutex);
    std::tm tm;
#ifdef _WIN32
    localtime_s(&tm, &expire_time);
#else
    localtime_r(&expire_time, &tm);
#endif
    std::stringstream ss;
    ss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");  // 适配MySQL DATETIME格式
    return ss.str();
}

class AuthServiceImpl final : public auth::AuthService::Service {
public:
    grpc::Status Login(grpc::ServerContext* context, const auth::LoginRequest* request, auth::LoginResponse* response) override {
        std::string user_id = request->user_id();
        std::string password = request->password();

        auto mysql = ConnectionPool::get_one_connection();
        if (!mysql) {
            response->set_success(false);
            response->set_message("数据库连接失败");
            return grpc::Status::OK;
        }

        // 验证用户名密码
        char sql[1024] = {0};
        snprintf(sql, sizeof(sql), 
                 "SELECT * FROM user_info WHERE user_id='%s' AND password='%s'", 
                 user_id.data(), password.data());
        
        if (!mysql->query(sql) || !mysql->next()) {
            response->set_success(false);
            response->set_message("用户名或密码错误");
            return grpc::Status::OK;
        }

        // 生成并存储Token
        std::string token = generate_token();
        std::string expire_time = calculate_expire_time();

        // 删除旧Token
        char delete_sql[1024] = {0};
        snprintf(delete_sql, sizeof(delete_sql),
                "DELETE FROM user_token WHERE user_id='%s'", user_id.data());
        if (!mysql->query(delete_sql)) {
            response->set_success(false);
            response->set_message("登录失败：清除旧Token失败");
            return grpc::Status::OK;
        }

        // 插入新Token
        char insert_sql[1024] = {0};
        snprintf(insert_sql, sizeof(insert_sql),
                "INSERT INTO user_token (user_id, token, expire_time) VALUES ('%s', '%s', '%s')",
                user_id.data(), token.data(), expire_time.data());
        if (mysql->query(insert_sql)) {
            response->set_success(true);
            response->set_message("登录成功");
            response->set_token(token);
        } else {
            response->set_success(false);
            response->set_message("登录失败：存储新Token失败");
        }

        return grpc::Status::OK;
    }

    grpc::Status Register(grpc::ServerContext* context, const auth::RegisterRequest* request, auth::RegisterResponse* response) override {
        std::string user_id = request->user_id();
        std::string password = request->password();
        std::string name = request->name();
        std::string email = request->email();

        std::cout << "接收到注册请求：user_id=" << user_id << ", name=" << name << std::endl;

        auto mysql = ConnectionPool::get_one_connection();
        if (!mysql) {
            response->set_success(false);
            response->set_message("数据库连接失败");
            return grpc::Status::OK;
        }

        // 检查用户是否已存在
        char check_sql[1024] = {0};
        snprintf(check_sql, sizeof(check_sql), 
                 "SELECT * FROM user_info WHERE user_id='%s'", user_id.data());
        mysql->query(check_sql);
        if (mysql->next()) {
            response->set_success(false);
            response->set_message("用户已存在，无法重复注册");
            return grpc::Status::OK;
        }

        // 插入新用户
        char insert_sql[1024] = {0};
        snprintf(insert_sql, sizeof(insert_sql), 
                 "INSERT INTO user_info (user_id, password, name, email) VALUES ('%s', '%s', '%s', '%s')",
                 user_id.data(), password.data(), name.data(), email.data());
        if (mysql->query(insert_sql)) {
            std::cout << "用户注册成功：" << user_id << std::endl;
            response->set_success(true);
            response->set_message("注册成功");
        } else {
            response->set_success(false);
            response->set_message("注册失败：数据库操作错误");
        }

        return grpc::Status::OK;
    }

    // 整合后的verifyToken RPC方法：所有逻辑直接实现，通过Status返回错误
    grpc::Status verifyToken(grpc::ServerContext* context, const auth::AuthInfo* request, auth::AuthInfoRes* response) override {
        std::string user_id = request->user_id();
        std::string token = request->token();

        std::cout << "接收到Token验证请求：user_id=" << user_id << std::endl;

        // 1. 检查参数合法性
        if (user_id.empty() || token.empty()) {
            return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, "用户ID或Token不能为空");
        }

        // 2. 获取数据库连接
        auto mysql = ConnectionPool::get_one_connection();
        if (!mysql) {
            return grpc::Status(grpc::StatusCode::INTERNAL, "数据库连接失败，无法验证Token");
        }

        // 3. 执行Token验证查询
        char check_sql[1024] = {0};
        snprintf(check_sql, sizeof(check_sql),
                 "SELECT * FROM user_token WHERE user_id='%s' AND token='%s' AND expire_time > NOW()",
                 user_id.data(), token.data());

        // 4. 检查查询结果
        if (!mysql->query(check_sql)) {  // 查询执行失败
            return grpc::Status(grpc::StatusCode::INTERNAL, "数据库查询失败，无法验证Token");
        }
        if (!mysql->next()) {  // 无匹配记录（Token无效或过期）
            return grpc::Status(grpc::StatusCode::UNAUTHENTICATED, "Token无效或已过期，请重新登录");
        }

        // 5. 验证通过
        response->set_success(true);
        response->set_message("Token验证通过");
        return grpc::Status::OK;
    }
};

void RunServer() {
    std::string server_address("0.0.0.0:50052");
    AuthServiceImpl service;

    grpc::ServerBuilder builder;
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
    builder.RegisterService(&service);

    std::unique_ptr<grpc::Server> server(builder.BuildAndStart());
    std::cout << "Auth Service 启动成功，监听地址：" << server_address << std::endl;
    server->Wait();
}

int main() {
    RunServer();
    return 0;
}