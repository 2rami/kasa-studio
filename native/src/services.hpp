#pragma once
#include "platform.hpp"
#include "state.hpp"
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

namespace studio {
struct Input { std::string name; float db = 0; bool muted = false; };
struct ObsState {
    bool connected = false, connecting = false, streaming = false, recording = false;
    std::string scene, error, preview;
    int previewSerial = 0;
    std::vector<std::string> scenes;
    std::vector<Input> inputs;
};
struct RvcState { bool connected = false; Json info = Json::object(); std::string error; };
struct LiveState { bool connected = false; Json info = Json::object(); };
struct ShopItem { std::string id, name, page, thumb; int price = 0; };
class Services {
public:
    explicit Services(Config& config);
    ~Services();
    ObsState obs; RvcState rvc; LiveState live; Signal signal;
    std::vector<std::string> agentModels;
    Json messages = Json::array();
    std::deque<std::pair<double, std::string>> events;
    std::string error, notice, agentKey;
    int busy = 0, localPort = 0;
    bool chatBusy = false;
    bool rvcBusy = false, liveBusy = false, agentBusy = false, importBusy = false, shopBusy = false, receiveBusy = false;
    std::vector<ShopItem> shop;
    bool obsPending(const std::string& request) const;
    void update();
    void connectObs(const std::string& password);
    void disconnectObs();
    void obsCall(const std::string& type, const Json& data = Json::object(), std::function<void(Json)> result = {});
    void refreshObs();
    void addOverlay();
    void fetchObsPreview();
    void connectRvc();
    bool rvcReady() const;
    void setRvc(const std::string& key, const Json& value);
    void startRvc();
    void uploadRvc(const std::vector<std::string>& files);
    void connectLive();
    void pollLive();
    void launchLive();
    bool liveStarting() const;
    void liveCall(const std::string& path, const Json& body = Json::object());
    // 앱을 꺼도 변환기는 따로 남아 소리를 계속 내보내므로 끄기 전에 부른다.
    void releaseLive();
    // 시험은 시스템 권한 창 대신 이것을 바꿔 끼운다.
    std::function<void(std::function<void(bool)>)> askMicrophone = platform::requestMicrophone;
    void probeAgent();
    void chat(const std::string& text);
    void setSignal(const Json& value);
    void importAvatar(const std::string& path);
    void loadShop();
    void receivePurchase(const std::string& link);
    void log(const std::string& text);
    void save();
    std::string agentCommand() const;
    Json diagnostic() const;
private:
    Config& config_;
    platform::Socket socket_;
    struct Pending { double deadline; std::function<void(Json)> result; std::string type; };
    std::map<std::string, Pending> requests_;
    int sequence_ = 0, generation_ = 0;
    double connectDeadline_ = 0, livePolled_ = 0, liveStartDeadline_ = 0;
    std::string obsPassword_, token_;
    struct Inbox { std::mutex mutex; std::deque<Json> items; void push(Json item); };
    std::shared_ptr<Inbox> inbox_;
    struct Job { std::function<Json()> work; std::function<void(Json)> done; };
    std::mutex jobsMutex_; std::condition_variable jobsCv_;
    std::deque<std::pair<int, Job>> jobs_;
    struct Completion { std::function<void(Json)> done; std::function<void()> failed; };
    std::map<int, Completion> completions_;
    std::thread worker_, apiThread_;
    bool stopping_ = false;
    std::atomic<bool> requestCancelled_ {false};
    int jobId_ = 0;
    struct Api; std::unique_ptr<Api> api_;
    void enqueue(std::function<Json()> work, std::function<void(Json)> done, std::function<void()> failed = {});
    void receiveObs(const Json& packet);
    void refreshLive(bool background);
    void sendLive(const std::string& path, const Json& body);
    void withMicrophone(std::function<void()> next);
    bool livePolling_ = false, launchedLive_ = false;
    std::function<void()> afterMicrophone_;
};
}
