#pragma once

#include <cppkafka/cppkafka.h>
#include <iomanip>
#include <string>
#include <vector>
#include <sstream>
#include <mutex>
#include "userchat.h"  // 依赖UserChat和TerminalUtils

class KafkaConsumer {
public:
    // 构造函数：初始化Kafka配置和用户ID
    KafkaConsumer():
        config_({{"bootstrap.servers", "localhost:9092"},
               {"auto.offset.reset", "earliest"},
               {"enable.auto.commit", "false"}}) 
        {}


    // 拉取单人聊天历史消息（原有逻辑，保持不变）
    void fetchAndShowHistory(int& last_msg_line_, int input_line, std::mutex& msg_line_mutex,const std::string& current_user_id, const std::string& peer_id) {
        current_user_id_=current_user_id,peer_id_=peer_id,topic_=generateTopic();//选择完聊天对象后才调用这个函数
        last_msg_line_=3;
        config_.set("group.id", "chat-client-" + current_user_id_ + "-" + peer_id_+std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
        cppkafka::Consumer consumer(config_);
        try {
            consumer.subscribe({topic_});

            int msg_count = 0;
            cppkafka::Message msg;
            while (msg=consumer.poll(std::chrono::milliseconds(500))) {
                if (!msg) continue;
                if(msg.get_error())
                {
                    if (!msg.is_eof()) {
                        std::cout << "[ERROR] " << msg.get_error() << "\n";
                        last_msg_line_++;
                    }
                    continue;
                }
                parseAndShowMessage(msg, last_msg_line_, input_line, msg_line_mutex, false);
                msg_count++;
            
            }
        } catch (const cppkafka::Exception& e) {
            std::cerr << "                                           拉取历史消息失败: " << e.what() << std::endl;
            std::cout << "===================================================================================\n" << std::endl;
            last_msg_line_+=3;
        }
    }

    // 新增：拉取群聊历史消息
    void fetchAndShowGroupHistory(int& last_msg_line_, int input_line, std::mutex& msg_line_mutex, const std::string& current_user_id, const std::string& group_name) {
        current_user_id_ = current_user_id;
        std::string topic = group_name;  // 群聊主题=群名
        // 群聊消费者组ID：避免与其他客户端冲突
        config_.set("group.id", "group-chat-client-" + current_user_id_ + "-" + group_name + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
        cppkafka::Consumer consumer(config_);
        try {
            consumer.subscribe({topic});

            int msg_count = 0;
            cppkafka::Message msg;
            while (msg = consumer.poll(std::chrono::milliseconds(500))) {
                if (!msg) continue;
                if (msg.get_error()) {
                    if (!msg.is_eof()) {
                        std::cout << "[ERROR] " << msg.get_error() << "\n";
                        last_msg_line_++;
                    }
                    continue;
                }
                parseAndShowMessage(msg, last_msg_line_, input_line, msg_line_mutex, true);  // 标记为群聊消息
                msg_count++;
            }
        } catch (const cppkafka::Exception& e) {
            std::cerr << "                                           拉取群聊历史消息失败: " << e.what() << std::endl;
            std::cout << "===================================================================================\n" << std::endl;
            last_msg_line_ += 3;
        }
    }

    // 新增：实时监听群聊消息
    void fetchAndShowRealTimeGroupMessages(const std::string& current_user_id, const std::string& group_name, 
                                          std::mutex& msg_line_mutex, int& last_msg_line_, int input_line, 
                                          std::atomic<bool>& stop_flag) {
        current_user_id_ = current_user_id;
        std::string topic = group_name;
        config_.set("group.id", "group-chat-real-time-" + current_user_id_ + "-" + group_name);
        cppkafka::Consumer consumer(config_);
        consumer.subscribe({topic});

        try {
            while (!stop_flag) {  // 由外部控制停止
                cppkafka::Message msg = consumer.poll(std::chrono::milliseconds(300));
                if (!msg) continue;
                if (msg.get_error()) {
                    if (!msg.is_eof()) {
                        std::cerr << "[ERROR] 群聊实时消息监听失败: " << msg.get_error() << "\n";
                    }
                    continue;
                }
                // 解析并显示实时群消息
                std::lock_guard<std::mutex> lock(msg_line_mutex);
                TerminalUtils::saveCursor();
                parseAndShowMessage(msg, last_msg_line_, input_line, msg_line_mutex, true);
                TerminalUtils::restoreCursor();
            }
        } catch (const cppkafka::Exception& e) {
            std::cerr << "                                           群聊实时消息监听异常: " << e.what() << std::endl;
        }
    }

private:
    std::string broker_;         
    std::string current_user_id_;
    std::string peer_id_;        
    std::string topic_;          
    cppkafka::Configuration config_;

    // 生成单人聊天主题（原有逻辑，保持不变）
    std::string generateTopic() {
        std::string topic_prefix = "chat-";
        if (current_user_id_ < peer_id_) {
            return topic_prefix + current_user_id_ + "-" + peer_id_;
        } else {
            return topic_prefix + peer_id_ + "-" + current_user_id_;
        }
    }

    // 格式化时间戳（秒数 -> 可读字符串）（原有逻辑，保持不变）
    std::string formatTimestamp(int64_t seconds) {
        std::time_t time = static_cast<std::time_t>(seconds);
        std::tm tm = *std::localtime(&time);
        std::stringstream ss;
        ss << std::put_time(&tm, "%a %b %d %H:%M:%S %Y");
        return ss.str();
    }

    // 改造：支持解析显示单人/群聊消息
    void parseAndShowMessage(const cppkafka::Message& msg,int& last_msg_line_, int input_line, std::mutex& msg_line_mutex, bool is_group_msg) {
        std::string payload = msg.get_payload();
        std::vector<std::string> parts;
        std::stringstream ss(payload);
        std::string part;

        // 按":"分割消息（适配服务端格式：sender:receiver/group:timestamp:content）
        while (std::getline(ss, part, ':')) {
            parts.push_back(part);
        }
        if (parts.size() < 4) {
            return;  // 格式错误，跳过
        }

        // 解析消息字段
        std::string sender = parts[0];
        int64_t timestamp = std::stoll(parts[2]);
        std::string content;
        for (size_t i = 3; i < parts.size(); ++i) {
            content += (i == 3 ? "" : ":") + parts[i];  // 处理content中可能的":"
        }

        // 构造显示消息（群聊消息追加发送者ID）
        std::string time_str = formatTimestamp(timestamp);
        std::string display_msg;
        if (is_group_msg) {
            display_msg = "[" + time_str + "] " + sender + ": " + content;  // 群聊显示发送者
        } else {
            display_msg = "[" + time_str + "]: " + content;  // 单人聊天保持原有格式
        }

        // 追加到界面
        UserChat::appendMessage(display_msg, last_msg_line_, input_line, (sender == current_user_id_) ? "write" : "read");
    }
};