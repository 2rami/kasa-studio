#include "services.hpp"
#include "httplib.h"
#include "test_zip.hpp"
#include <atomic>
#include <cassert>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>

using namespace studio;
struct Mock {
    httplib::Server server;
    std::thread thread;
    int port = 0;
    void start() { port = server.bind_to_any_port("127.0.0.1"); thread = std::thread([this] { server.listen_after_bind(); }); server.wait_until_ready(); }
    ~Mock() { server.stop(); if (thread.joinable()) thread.join(); }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port); }
};
static void waitFor(Services& services, const std::function<bool()>& predicate) {
    const double deadline = now()+10;
    while (now()<deadline) { services.update(); if (predicate()) return; if (!services.error.empty()) throw std::runtime_error(services.error); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
    throw std::runtime_error("시험 서버 응답 시간 초과");
}
int main() {
    const auto directory = fs::temp_directory_path() / ("kasa-native-integration-"+platform::randomToken().substr(0,12)); fs::create_directories(directory);
    try {
        Mock peer;
        Json info = {{"status","OK"},{"enableServerAudio",0},{"serverAudioStated",0},{"modelSlotIndex",0},{"serverInputDeviceId",3},{"serverOutputDeviceId",7},{"tran",0},{"modelSlots",Json::array({{{"slotIndex",0},{"name","기존 음성"},{"modelFile","existing.pth"},{"voiceChangerType","RVC"}}})}};
        info["modelSlots"].push_back(nullptr);
        std::mutex mutex; std::vector<Json> calls; std::vector<std::string> chunks;
        std::atomic<bool> authenticated{false},recorded{false},loaded{false};
        std::string currentScene="대화";
        peer.server.WebSocket("/obs", [&](const httplib::Request&, httplib::ws::WebSocket& socket) {
            socket.set_read_timeout(1);
            socket.send(Json({{"op",0},{"d",{{"obsWebSocketVersion","5.0.0"},{"rpcVersion",1},{"authentication",{{"salt","test-salt"},{"challenge","test-challenge"}}}}}}).dump());
            std::string raw;
            for (;;) {
                auto result = socket.read(raw); if (result==httplib::ws::Timeout) continue; if (result==httplib::ws::Fail) break;
                auto packet=Json::parse(raw); int op=packet.at("op"); auto data=packet.at("d");
                if (op==1) { assert(data.at("authentication")==platform::sha256Base64(platform::sha256Base64("passwordtest-salt")+"test-challenge")); authenticated=true; socket.send("{\"op\":2,\"d\":{\"negotiatedRpcVersion\":1}}"); continue; }
                assert(op==6); assert(data.at("requestData").is_object());
                { std::lock_guard lock(mutex); calls.push_back(data); }
                std::string type=data.at("requestType"); Json response=Json::object();
                if (type=="GetSceneList") response={{"currentProgramSceneName",currentScene},{"scenes",Json::array({{{"sceneName","대화"}},{{"sceneName","게임"}}})}};
                if (type=="GetInputList") response={{"inputs",Json::array({{{"inputName","Mic"}}})}};
                if (type=="GetInputVolume") response={{"inputVolumeDb",-12}};
                if (type=="GetInputMute") response={{"inputMuted",false}};
                if (type=="GetStreamStatus") response={{"outputActive",false}};
                if (type=="GetRecordStatus") response={{"outputActive",recorded.load()}};
                if (type=="SetCurrentProgramScene") currentScene=data["requestData"]["sceneName"];
                if (type=="StartRecord") recorded=true;
                if (type=="StopRecord") recorded=false;
                socket.send(Json({{"op",7},{"d",{{"requestType",type},{"requestId",data.at("requestId")},{"requestStatus",{{"result",true},{"code",100}}},{"responseData",response}}}}).dump());
            }
        }, [](const std::vector<std::string>&) { return std::string("obswebsocket.json"); });
        Json liveState = {{"engine","kasa-live"},{"running",false},{"status","멈춤"},{"latency_ms",0},{"knobs",{{"semitones",0.0}}},{"sliders",Json::array({{{"key","semitones"},{"label","음높이"},{"min",-12},{"max",12},{"step",0.5},{"unit","반음"},{"hint",""}}})},{"devices",{{"input",Json::array({{{"index",1},{"name","마이크"}}})},{"output",Json::array({{{"index",4},{"name","헤드폰"}}})}}},{"input",1},{"output",4},{"monitor",-1}};
        std::atomic<bool> liveUp{false}; std::atomic<int> liveQuits{0};
        peer.server.Get("/live/state", [&](const auto&,auto& response) { if (!liveUp) { response.status=503; return; } std::lock_guard lock(mutex); response.set_content(liveState.dump(),"application/json"); });
        peer.server.Post(R"(/live/(set|device|start|stop|quit))", [&](const auto& request,auto& response) {
            std::lock_guard lock(mutex); const std::string verb=request.matches[1]; const auto body=Json::parse(request.body);
            if (verb=="start"&&liveState["output"]==9) { response.set_content("{\"status\":\"ERROR\",\"msg\":\"장치를 열 수 없어요.\"}","application/json"); return; }
            if (verb=="quit") ++liveQuits; if (verb=="set") liveState["knobs"].update(body); else if (verb=="device") liveState.update(body); else liveState["running"]=verb=="start";
            response.set_content(liveState.dump(),"application/json");
        });
        peer.server.Get("/info", [&](const auto&,auto& response) { response.set_content(info.dump(),"application/json"); });
        peer.server.Post("/update_settings", [&](const auto& request,auto& response) { auto key=request.form.get_field("key"),value=request.form.get_field("val"); assert(!key.empty()); info[key]=key=="f0Detector"?Json(value):Json::parse(value); response.set_content(info.dump(),"application/json"); });
        peer.server.Post("/upload_file", [&](const auto& request,auto& response) { const auto file=request.form.get_file("file"); assert(!file.content.empty()); chunks.push_back(request.form.get_field("filename")); response.set_content("{\"status\":\"OK\"}","application/json"); });
        peer.server.Post("/concat_uploaded_file", [](const auto& request,auto& response) { assert(!request.form.get_field("filename").empty()); response.set_content("{\"status\":\"OK\"}","application/json"); });
        peer.server.Post("/load_model", [&](const auto& request,auto& response) { const auto params=Json::parse(request.form.get_field("params")); assert(params.at("slot")==1); assert(params.at("voiceChangerType")=="RVC"); assert(params["files"].size()==2); info["modelSlots"].push_back({{"slotIndex",1},{"name","새 음성"},{"modelFile","voice.pth"},{"voiceChangerType","RVC"}}); loaded=true; response.set_content("{\"status\":\"OK\"}","application/json"); });
        peer.server.Get("/v1/models", [](const auto&,auto& response) { response.set_content("{\"data\":[{\"id\":\"test-partner\"}]}","application/json"); });
        peer.server.Post("/v1/chat/completions", [](const auto& request,auto& response) { assert(request.get_header_value("Authorization")=="Bearer test-secret-key"); auto data=Json::parse(request.body); assert(data.at("model")=="test-partner"); assert(data["messages"].back()["content"]=="안녕하세요"); Json reply={{"text","반가워요."},{"emotion","smile"},{"motion","Nod"}}; response.set_content(Json({{"choices",Json::array({{{"message",{{"content",reply.dump()}}}}})}}).dump(),"application/json"); });
        const std::string key="ncPwRIA_Ht5aSuySCC1Z6E66";
        const auto manifest=Json({{"Version",3},{"FileReferences",{{"Moc","avatar.moc3"},{"Textures",Json::array({"tex.png"})}}}}).dump();
        writeZip(directory/"shop.zip",{{"mix/mix.model3.json",manifest},{"mix/avatar.moc3","MOC3"},{"mix/tex.png","test"}});
        std::string shopZip; { std::ifstream input(directory/"shop.zip",std::ios::binary); shopZip.assign(std::istreambuf_iterator<char>(input),{}); }
        fs::remove(directory/"shop.zip");
        peer.server.Get("/api/catalog",[](const auto&,auto& response){ response.set_content(Json({{"products",Json::array({{{"id","mix_016"},{"name","MIX 016"},{"status","sale"},{"price",10000}},{{"id","witch"},{"name","WITCH"},{"status","soon"}},{{"id","../x"},{"status","sale"},{"price",1}}})}}).dump(),"application/json"); });
        peer.server.Get("/img/models/mix_016/card.png",[](const auto&,auto& response){ response.set_content("PNG","image/png"); });
        peer.server.Get(R"(/api/orders/([\w-]+))",[&](const httplib::Request& request,auto& response){
            if (request.get_param_value("key")!=key) { response.status=404; return; }
            const bool paid=request.matches[1]=="261123-PAID01";
            response.set_content((paid?Json({{"state","paid"},{"productName","MIX 016"},{"files",Json::array({"mix_016.zip"})}}):Json({{"state","pending"}})).dump(),"application/json");
        });
        peer.server.Get("/api/orders/261123-PAID01/files/mix_016.zip",[&](const httplib::Request& request,auto& response){
            if (request.get_param_value("key")!=key) { response.status=404; return; }
            response.set_content(shopZip,"application/zip");
        });
        peer.start();
        Config config; config.load(directory,directory); config.obsUrl="ws://127.0.0.1:"+std::to_string(peer.port)+"/obs"; config.rvcUrl=peer.url(); config.agentUrl=peer.url()+"/v1";
        {
            Services services(config); services.agentKey="test-secret-key";
            services.connectObs("password"); waitFor(services,[&] { return services.obs.connected&&!services.obs.inputs.empty(); });
            assert(authenticated); assert(services.obs.scene=="대화"); assert(services.obs.inputs[0].db==-12);
            bool changed=false; services.obsCall("SetCurrentProgramScene",{{"sceneName","게임"}},[&](Json){changed=true;services.refreshObs();}); waitFor(services,[&]{return changed&&services.obs.scene=="게임";});
            bool recording=false; services.obsCall("StartRecord",{},[&](Json){recording=true;}); waitFor(services,[&]{return recording;}); assert(recorded);
            bool stopped=false; services.obsCall("StopRecord",{},[&](Json){stopped=true;}); waitFor(services,[&]{return stopped;}); assert(!recorded);
            services.connectRvc(); waitFor(services,[&]{return services.rvc.connected&&services.busy==0;});
            assert(services.rvc.info["modelSlots"].size()==1);
            assert(services.rvcReady());
            services.rvc.info["modelSlotIndex"]=99; assert(!services.rvcReady());
            services.startRvc(); assert(!services.rvcBusy && !services.error.empty()); services.error.clear();
            services.rvc.info["modelSlotIndex"]=0;
            services.rvc.info["modelSlots"][0]["voiceChangerType"]="Other"; assert(!services.rvcReady());
            services.rvc.info["modelSlots"][0]["voiceChangerType"]="RVC";
            services.setRvc("tran",7); waitFor(services,[&]{return services.busy==0;}); assert(services.rvc.info["tran"]==7);
            services.startRvc(); waitFor(services,[&]{return services.busy==0;}); assert(services.rvc.info["serverAudioStated"]==1);
            services.setRvc("serverAudioStated",0); waitFor(services,[&]{return services.busy==0;});
            config.rvcUrl=peer.url()+"/missing"; services.setRvc("tran",1); waitFor(services,[&]{return services.busy==0;}); assert(!services.rvc.connected); assert(!services.error.empty());
            services.error.clear(); config.rvcUrl=peer.url(); services.connectRvc(); waitFor(services,[&]{return services.busy==0&&services.rvc.connected;});
            std::vector<char> bytes(1024*1024+20,'x'); std::ofstream model(directory/"voice.pth",std::ios::binary); model.write(bytes.data(),bytes.size()); model.close(); std::ofstream(directory/"voice.index")<<"index";
            services.uploadRvc({(directory/"voice.pth").string(),(directory/"voice.index").string()}); waitFor(services,[&]{return services.busy==0;});
            assert(loaded); assert((chunks==std::vector<std::string>{"voice.pth_0","voice.pth_1","voice.index_0"}));
            const auto settle=[&]{ const double deadline=now()+10; do { services.update(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); } while (services.busy>0&&now()<deadline); };
            config.liveUrl=peer.url()+"/live";
            bool micAllowed=true; int micAsked=0; services.askMicrophone=[&](std::function<void(bool)> done) { ++micAsked; done(micAllowed); };
            services.liveCall("/start"); assert(!services.error.empty()&&!services.liveBusy); services.error.clear();
            services.connectLive(); settle(); assert(!services.live.connected&&!services.error.empty()); services.error.clear();
            services.launchLive(); assert(!services.error.empty()&&!services.liveStarting()); services.error.clear();
            liveUp=true; services.connectLive(); waitFor(services,[&]{return services.busy==0&&services.live.connected;});
            services.liveCall("/set",{{"semitones",2.5}}); waitFor(services,[&]{return services.busy==0;}); assert(services.live.info["knobs"]["semitones"]==2.5);
            services.liveCall("/start"); waitFor(services,[&]{return services.busy==0;}); assert(services.live.info["running"]==true&&micAsked==1);
            services.releaseLive(); { std::lock_guard lock(mutex); assert(liveState["running"]==false&&liveQuits==0); }
            micAllowed=false; services.liveCall("/start"); settle(); assert(services.error.find("마이크")!=std::string::npos&&!services.liveBusy); { std::lock_guard lock(mutex); assert(liveState["running"]==false); } services.error.clear(); micAllowed=true;
            services.liveCall("/stop"); waitFor(services,[&]{return services.busy==0;}); assert(services.live.info["running"]==false);
            services.liveCall("/device",{{"monitor",4}}); waitFor(services,[&]{return services.busy==0;}); assert(services.live.info["monitor"]==4);
            services.liveCall("/device",{{"output",9}}); waitFor(services,[&]{return services.busy==0;});
            services.liveCall("/start"); settle(); assert(services.error.find("장치")!=std::string::npos&&services.live.connected&&services.live.info["running"]==false); services.error.clear();
            liveUp=false; std::this_thread::sleep_for(std::chrono::milliseconds(1050)); services.pollLive(); settle(); assert(!services.live.connected); services.error.clear();
#ifdef _WIN32
            const auto launcher=directory/"live.cmd"; std::ofstream(launcher)<<"@exit /b 0\r\n";
#else
            const auto launcher=directory/"live.sh"; std::ofstream(launcher)<<"exit 0\n";
#endif
            config.liveLauncher=launcher.string(); services.releaseLive(); assert(liveQuits==0);
            micAllowed=false; services.launchLive(); settle(); assert(services.error.find("마이크")!=std::string::npos&&!services.liveStarting()); services.error.clear(); micAllowed=true;
            services.launchLive(); settle(); assert(services.error.empty()&&services.liveStarting());
            services.releaseLive(); assert(liveQuits==1);
            services.probeAgent(); waitFor(services,[&]{return services.busy==0;}); assert(config.agentModel=="test-partner");
            services.chat("안녕하세요"); waitFor(services,[&]{return services.busy==0&&!services.chatBusy;}); assert(services.messages.size()==2); assert(services.signal.emotion=="smile"); assert(services.signal.motion=="Nod");
            config.shopUrl=peer.url(); services.loadShop(); waitFor(services,[&]{return services.busy==0&&!services.shopBusy;});
            assert(services.shop.size()==1&&services.shop[0].id=="mix_016"&&services.shop[0].price==10000&&services.shop[0].page==peer.url()+"/model.html?id=mix_016"&&fs::exists(services.shop[0].thumb));
            const auto before=config.models.size();
            services.receivePurchase("받기 코드 아님"); assert(!services.error.empty()&&!services.receiveBusy); services.error.clear();
            services.receivePurchase(peer.url()+"/order.html?no=261123-wait01&key="+key); settle(); assert(services.error.find("결제 확인 전")!=std::string::npos&&!services.receiveBusy); services.error.clear();
            services.receivePurchase(peer.url()+"/order.html?no=261123-PAID01&key=wrongwrongwrongwrong"); settle(); assert(services.error.find("찾을 수 없")!=std::string::npos); services.error.clear();
            assert(config.models.size()==before);
            services.receivePurchase(peer.url()+"/order.html?no=261123-PAID01&key="+key); waitFor(services,[&]{return services.busy==0&&!services.receiveBusy;});
            assert(config.models.size()==before+1&&config.models.back().name=="MIX 016"&&config.modelId==config.models.back().id&&fs::exists(config.models.back().path));
            assert(!fs::exists(directory/"receive-261123-PAID01.zip"));
            std::ifstream settings(directory/"settings.json"); std::string persisted{std::istreambuf_iterator<char>(settings),std::istreambuf_iterator<char>()}; assert(persisted.find("test-secret-key")==std::string::npos); assert(persisted.find("password")==std::string::npos);
            { std::lock_guard lock(mutex); for (const auto& call:calls) assert(call.at("requestType")!="StartStream"); }
        }
        std::atomic<bool> slowEntered {false};
        peer.server.Get("/slow/info",[&](const auto&,auto& response){slowEntered=true;std::this_thread::sleep_for(std::chrono::milliseconds(600));response.set_content(info.dump(),"application/json");});
        config.rvcUrl=peer.url()+"/slow";
        double closing=0;
        {
            Services pending(config); pending.connectRvc();
            const double deadline=now()+3; while (!slowEntered && now()<deadline) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            assert(slowEntered); closing=now();
        }
        assert(now()-closing<.5);
        peer.server.stop(); if (peer.thread.joinable()) peer.thread.join();
        fs::remove_all(directory); std::cout<<"OBS 인증·장면·녹화, RVC 설정·분할 업로드, 실시간 변환기 연결·조절·거절, 에이전트 대화·취소, 상점 목록·구매 모델 받기 통과\n"; return 0;
    } catch (const std::exception& error) { fs::remove_all(directory); std::cerr<<error.what()<<'\n'; return 1; }
}
