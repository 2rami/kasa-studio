#include "state.hpp"
#ifdef _WIN32
#include <windows.h>
#endif
#include "platform.hpp"
#include "services.hpp"
#include "test_zip.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <thread>

int main() {
    using namespace studio;
    const auto directory=fs::temp_directory_path()/("kasa-native-test-"+platform::randomToken().substr(0,12));
    fs::create_directories(directory);
    try {
#ifdef _WIN32
        // 매니페스트의 UTF-8 코드 페이지가 빠지면 std::string 경로가 CP949로 해석된다.
        assert(GetACP()==CP_UTF8);
#endif
        assert(!safeRelative("../private")); assert(!safeRelative("/etc/private")); assert(!safeRelative("x/../../private")); assert(!safeRelative("x\\private")); assert(safeRelative("textures/tex.png"));
        assert(serviceUrlValid("ws://127.0.0.1:4455",true)); assert(!serviceUrlValid("file:///tmp/test")); assert(!serviceUrlValid("http://user:pass@localhost"));
        validateSignal({{"text","준비됐어요."},{"emotion","smile"},{"motion","Nod"}});
        bool invalid=false; try { validateSignal({{"emotion","invalid"}}); } catch (...) { invalid=true; } assert(invalid);
        invalid=false; try { validateRvcSetting("tran",200); } catch (...) { invalid=true; } assert(invalid);
        validateRvcSetting("tran",7); validateRvcSetting("f0Detector","rmvpe");
        {
            auto link=parsePurchaseLink("  https://shop.example/order.html?no=261123-abc2fk&key=ncPwRIA_Ht5aSuySCC1Z6E66#top \n");
            assert(link&&link->origin=="https://shop.example"&&link->no=="261123-ABC2FK"&&link->key=="ncPwRIA_Ht5aSuySCC1Z6E66");
            assert(parsePurchaseLink("http://127.0.0.1:4300/order?key=ncPwRIA_Ht5aSuySCC1Z6E66&no=261123-ABC2FK"));
            for (auto bad:{"https://shop.example/model.html?no=261123-ABC2FK&key=ncPwRIA_Ht5aSuySCC1Z6E66","https://shop.example/order.html?no=261123-ABC2FK","https://shop.example/order.html?no=261123-ABC2FK&key=ncPw/IA_Ht5aSuySCC1Z6E66",
                "https://user@shop.example/order.html?no=261123-ABC2FK&key=ncPwRIA_Ht5aSuySCC1Z6E66","file:///order.html?no=261123-ABC2FK&key=ncPwRIA_Ht5aSuySCC1Z6E66","https://shop.example/order.html?no=26&key=ncPwRIA_Ht5aSuySCC1Z6E66","261123-ABC2FK"})
                assert(!parsePurchaseLink(bad));
        }
        assert(platform::sha256Base64("abc")=="ungWv48Bz+pBQUDeXa4iI7ADYaOWF3qctBD/YfIAFa0=");
        Config config; config.load(directory,directory); config.agentName="테스트 파트너"; config.avatar.scale=1.2; assert(config.voiceEngine=="rvc"); config.voiceEngine="live"; config.liveLauncher="/tmp/voice.sh"; config.save();
        Config restored; restored.load(directory,directory); assert(restored.agentName=="테스트 파트너"); assert(restored.avatar.scale>1.19f); assert(restored.voiceEngine=="live"&&restored.liveLauncher=="/tmp/voice.sh"&&restored.liveUrl=="http://127.0.0.1:18765");
        assert(restored.tracking.sensitivity==2.f);
        auto legacy=config.json();legacy["version"]=3;legacy["tracking"]["sensitivity"]=1.f;
        std::ofstream(directory/"settings.json")<<legacy.dump();restored.load(directory,directory);assert(restored.tracking.sensitivity==2.f);
        legacy["tracking"]["sensitivity"]=1.5f;std::ofstream(directory/"settings.json")<<legacy.dump();restored.load(directory,directory);assert(restored.tracking.sensitivity==1.5f);
        legacy["version"]=4;legacy["tracking"]["sensitivity"]=1.f;std::ofstream(directory/"settings.json")<<legacy.dump();restored.load(directory,directory);assert(restored.tracking.sensitivity==1.f);
        restored.tracking.sensitivity=3.5f;restored.save();Config highGain;highGain.load(directory,directory);assert(highGain.tracking.sensitivity==3.5f);
        fs::create_directories(directory/"model/textures"); std::ofstream(directory/"model/avatar.moc3")<<"MOC3"; std::ofstream(directory/"model/textures/tex.png")<<"test";
        std::ofstream(directory/"model/avatar.model3.json")<<Json({{"Version",3},{"FileReferences",{{"Moc","avatar.moc3"},{"Textures",Json::array({"textures/tex.png"})}}}}).dump();
        auto model=inspectModel(directory/"model/avatar.model3.json"); assert(model.name=="avatar");
        const auto manifest=readJson(directory/"model/avatar.model3.json").dump();
        writeZip(directory/"model.zip",{{"avatar/avatar.model3.json",manifest},{"avatar/avatar.moc3","MOC3"},{"avatar/textures/tex.png","test"}});
        auto imported=importModel(directory/"model.zip",directory); assert(imported.name=="avatar"); assert(fs::exists(imported.path));
        writeZip(directory/"korean.zip",{{"한글 모델/아바타.model3.json",manifest},{"한글 모델/avatar.moc3","MOC3"},{"한글 모델/textures/tex.png","test"}});
        auto korean=importModel(directory/"korean.zip",directory); assert(korean.name=="아바타"); assert(fs::exists(korean.path)); assert(korean.path.find("한글 모델")!=std::string::npos);
        writeZip(directory/"escape.zip",{{"../escape.model3.json",manifest}});
        invalid=false; try { importModel(directory/"escape.zip",directory); } catch (...) { invalid=true; } assert(invalid);
        assert(!fs::exists(directory/"models/escape.model3.json"));
        {
            Services services(config); assert(services.localPort>0);
            const auto origin="http://127.0.0.1:"+std::to_string(services.localPort);
            auto health=platform::request(origin+"/api/health"); assert(health.status==200);
            auto denied=platform::request(origin+"/api/agent/signal","POST","{}",{{"Content-Type","application/json"}}); assert(denied.status==401);
            std::ifstream input(directory/"agent-token"); std::string token; input>>token;
            auto accepted=platform::request(origin+"/api/agent/signal","POST",Json({{"text","반가워요."},{"emotion","smile"}}).dump(),{{"Content-Type","application/json"},{"X-Studio-Token",token}}); assert(accepted.status==200);
            services.update(); assert(services.signal.emotion=="smile");
            auto rejected=platform::request(origin+"/api/agent/signal","POST","{}",{{"Origin","https://example.com"},{"X-Studio-Token",token}}); assert(rejected.status==401);
            assert(services.diagnostic().dump().find(token)==std::string::npos);
        }
        fs::remove_all(directory); std::cout<<"설정·모델 경로·구매 내역 주소·OBS 인증 해시·RVC 검증·에이전트 수신 확인 완료\n"; return 0;
    } catch (const std::exception& error) { fs::remove_all(directory); std::cerr<<error.what()<<'\n'; return 1; }
}
