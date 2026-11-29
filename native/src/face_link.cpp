#include "tracking.hpp"
#include <cctype>
#include <deque>
#include <fstream>

namespace studio {
namespace {
bool hex(const std::string& value,size_t length) { return value.size()==length&&value.find_first_not_of("0123456789abcdef")==std::string::npos; }
std::string encode(const std::string& value) {
    static const char* digits="0123456789ABCDEF"; std::string result;
    for (unsigned char c:value) {
        if (std::isalnum(c)||c=='-'||c=='.'||c=='_'||c=='~'||c==':'||c=='/'||c=='@') result+=static_cast<char>(c);
        else { result+='%'; result+=digits[c>>4]; result+=digits[c&15]; }
    }
    return result;
}
}
struct PhoneLink::Impl {
    std::string room,key,code,url="wss://face.kasa.page/socket";
    platform::ServiceAdvertiser advertiser;
    platform::Socket socket;
    bool requested=false; double reconnectAt=0,ackAt=0;
    mutable std::mutex mutex;
    PhoneLinkState state;
    std::deque<std::pair<double,Json>> inbox;
    void push(Json value) { std::lock_guard lock(mutex); if(inbox.size()<128)inbox.emplace_back(now(),std::move(value)); }
};
PhoneLink::PhoneLink(const fs::path& directory) : impl_(std::make_shared<Impl>()) {
    auto self=impl_;
    if (const char* override=std::getenv("KASA_FACE_RELAY_URL")) self->url=override;
    const auto file=directory/"phone-pairing.json";
    if (!directory.empty() && fs::exists(file)) {
        try { auto value=readJson(file); self->room=value.value("room","");self->key=value.value("key",""); } catch(...) {}
    }
    if (!hex(self->room,32)||!hex(self->key,64)) {
        self->room=platform::randomToken().substr(0,32);self->key=(platform::randomToken()+platform::randomToken()).substr(0,64);
        if (!directory.empty()) { fs::create_directories(directory);const auto temp=directory/"phone-pairing.tmp";std::ofstream out(temp);out<<Json({{"room",self->room},{"key",self->key}}).dump();out.close();fs::permissions(temp,fs::perms::owner_read|fs::perms::owner_write);fs::rename(temp,file); }
    }
    self->code=std::to_string(10000000+std::stoul(self->key.substr(0,7),nullptr,16)%90000000);
}
PhoneLink::~PhoneLink() { stop(); }
std::string PhoneLink::code() const { return impl_->code; }
void PhoneLink::start(int port) {
    stop(); auto self=impl_; self->requested=true;
    if (!std::getenv("KASA_FACE_NO_DISCOVERY")) {
        const auto addresses=FaceTracker::addresses();
        auto weak=std::weak_ptr<Impl>(self);
        self->advertiser.publish("_kasaface._udp",platform::hostName(),port,addresses.empty()?"":addresses.front(),{{"v","1"},{"room",self->room},{"code",self->code}},[weak](std::string error){
            if(auto current=weak.lock()){std::lock_guard lock(current->mutex);current->state.advertised=error.empty();current->state.discoveryError=error;}
        });
    }
    self->reconnectAt=0;update();
}
void PhoneLink::update() {
    auto self=impl_;if(!self->requested)return;
    std::deque<std::pair<double,Json>> messages;
    {std::lock_guard lock(self->mutex);messages.swap(self->inbox);}
    for (auto& [at,value]:messages) {
        try {
            const auto type=value.value("type","");
            if(type=="failure") {std::lock_guard lock(self->mutex);self->state.online=false;self->state.peer=false;self->state.error=value.value("error","");self->state.frame={};}
            else if(type=="ready") {std::lock_guard lock(self->mutex);self->state.online=true;self->state.error.clear();}
            else if(type=="peer") {std::lock_guard lock(self->mutex);self->state.peer=value.value("connected",false);if(!self->state.peer)self->state.frame={};}
            else {
                auto frame=decodeFacePacket(value,self->code,at);
                {std::lock_guard lock(self->mutex);if(frame.session==self->state.frame.session&&frame.sequence<=self->state.frame.sequence)continue;self->state.frame=frame;self->state.peer=true;}
                if(now()-self->ackAt>.4) {self->ackAt=now();self->socket.send(Json({{"type","ack"},{"session",frame.session},{"sequence",frame.sequence}}).dump());}
            }
        } catch(...) {}
    }
    if(self->url.empty()||self->url=="off"||snapshot().online||now()<self->reconnectAt)return;
    if(!self->url.starts_with("wss://")&&!self->url.starts_with("ws://127.0.0.1:"))return;
    self->reconnectAt=now()+4;
    auto weak=std::weak_ptr<Impl>(self);
    self->socket.connect(self->url,[weak](std::string text){if(auto current=weak.lock()){try{current->push(Json::parse(text));}catch(...){}}},[weak](std::string error){if(auto current=weak.lock())current->push({{"type","failure"},{"error",error}});},"");
    self->socket.send(Json({{"room",self->room},{"key",self->key},{"role","host"}}).dump());
}
void PhoneLink::stop() {
    auto self=impl_;self->requested=false;self->socket.close();self->advertiser.stop();
    std::lock_guard lock(self->mutex);self->state={};self->inbox.clear();
}
PhoneLinkState PhoneLink::snapshot() const {std::lock_guard lock(impl_->mutex);return impl_->state;}
std::string PhoneLink::connectionUrl(int port) const {
    auto self=impl_;const auto addresses=FaceTracker::addresses();
    const std::pair<const char*,std::string> items[]={{"host",addresses.empty()?"":addresses.front()},{"port",std::to_string(port)},{"code",self->code},{"room",self->room},{"key",self->key},{"relay",self->url},{"name",platform::hostName()}};
    std::string result="kasaface://connect?";
    for (const auto& [name,value]:items) { if (result.back()!='?') result+='&'; result+=name; result+='='; result+=encode(value); }
    return result;
}
}
