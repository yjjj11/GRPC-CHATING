#pragma once
#include <cppkafka/cppkafka.h>
#include <string>
#include <mutex>
#include <queue>
#include <thread>
#include <condition_variable>  // 用于线程唤醒
#include <cstdlib>
#include <iostream>
#include "chat.grpc.pb.h"

class KafkaProducer {
public:
    // 构造函数：初始化Kafka配置、启动后台发送线程
    explicit KafkaProducer(const std::string& broker = "localhost:9092")
        : broker_(broker),
          config_({{"bootstrap.servers", broker_},
                   {"client.id", "chat-server-producer"},
                   {"acks", "1"},          
                   {"retries", "3"},      
                   {"linger.ms", "50"},   
                   {"batch.size", "16384"} 
                  }),
          producer_(config_),
          is_running_(true),  
          send_thread_(&KafkaProducer::processQueue, this)  {}


    // 析构函数：停止后台线程，确保队列中剩余消息发送完成
    ~KafkaProducer() {
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            is_running_ = false;  
        }
        cond_var_.notify_one();  
        if (send_thread_.joinable()) {
            send_thread_.join();
        }
        producer_.flush();  
        std::cout << "Kafka 生产者已关闭" << std::endl;
    }

    // 对外接口：将消息放入队列（非阻塞）
    void produceMessage(const chat::ChatMessage& msg) {
        try {
            std::string topic = generateTopic(msg.sender_id(), msg.receiver_id());
            std::string payload = buildPayload(msg);
            std::cout<<"生产者的topic是= "<<topic<<"\n";
            // 加锁将消息放入队列
            std::lock_guard<std::mutex> lock(queue_mutex_);
            msg_queue_.emplace(topic, payload); 
            cond_var_.notify_one(); 
            std::cerr << "消息入队成功: " <<"\n";
        } catch (const std::exception& e) {
            std::cerr << "消息入队失败: " << e.what() << std::endl;
        }
    }
    void produceGroupMessage(const chat::ChatMessage& msg, const std::string& group_name) {
        try {
            // 群聊主题命名规则："group-群名"（避免与单人聊天主题冲突）
            std::string topic = group_name;
            // 复用现有payload格式（发送者:群名:时间戳:内容）
            std::string payload = buildPayload(msg);
            std::cout << "群消息生产者的topic是= " << topic << "\n";
            
            // 放入消息队列，由后台线程发送
            std::lock_guard<std::mutex> lock(queue_mutex_);
            msg_queue_.emplace(topic, payload);
            cond_var_.notify_one();
            std::cerr << "群消息入队成功: " << "\n";
        } catch (const std::exception& e) {
            std::cerr << "群消息入队失败: " << e.what() << std::endl;
        }
    }

private:
    using QueueElement = std::pair<std::string, std::string>;

    std::string broker_;
    cppkafka::Configuration config_;
    cppkafka::Producer producer_;
    std::mutex producer_mtx_;  

    std::queue<QueueElement> msg_queue_; 
    std::mutex queue_mutex_;              
    std::condition_variable cond_var_;    
    bool is_running_;                    
    std::thread send_thread_;       

    // 后台线程：循环处理队列中的消息
    void processQueue() {
        while (true) {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            cond_var_.wait(lock, [this]() { 
                return !msg_queue_.empty() || !is_running_; 
            });

            // 如果线程需要停止且队列为空，退出循环
            if (!is_running_ && msg_queue_.empty()) {
                break;
            }
            auto [topic, payload] = msg_queue_.front();
            msg_queue_.pop();
            lock.unlock();  

            // 发送消息到Kafka（使用producer_mtx_确保生产者线程安全）
            try {
                std::lock_guard<std::mutex> prod_lock(producer_mtx_);
                producer_.produce(cppkafka::MessageBuilder(topic).payload(payload));
                std::cout<<"成功从线程池中获取要生产的kafka消息\n";
            } catch (const cppkafka::Exception& e) {
                std::cerr << "Kafka 消息发送失败（将重试）: " << e.what() << std::endl;
                lock.lock();
                msg_queue_.emplace(topic, payload);
                lock.unlock();
                std::this_thread::sleep_for(std::chrono::milliseconds(100));  // 延迟重试
            }
        }
    }

    std::string generateTopic(const std::string& user1, const std::string& user2) const {
        std::string topic_prefix = "chat-";
        return (user1 < user2) ? topic_prefix + user1 + "-" + user2 : topic_prefix + user2 + "-" + user1;
    }

    std::string buildPayload(const chat::ChatMessage& msg) const {
        return msg.sender_id() + ":" +
               msg.receiver_id() + ":" +
               std::to_string(msg.timestamp().seconds()) + ":" +
               msg.content();
    }
};