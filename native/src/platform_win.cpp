#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <wincodec.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <psapi.h>
#include <mmsystem.h>
#include <windns.h>
#include <sapi.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include "platform.hpp"
#include "qrcodegen.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

#ifndef SPCAT_VOICES
#define SPCAT_VOICES L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices"
#endif

namespace studio::platform {
namespace {
std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(size, L'\0'); MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size); return result;
}
std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0'); WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr); return result;
}
std::string systemMessage(DWORD code) {
    wchar_t* text = nullptr;
    const HMODULE http = GetModuleHandleW(L"winhttp.dll");
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | (http && code >= 12000 && code < 12200 ? FORMAT_MESSAGE_FROM_HMODULE : 0);
    const DWORD size = FormatMessageW(flags, http, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::string result = size ? narrow(std::wstring(text, size)) : "오류 코드 " + std::to_string(code);
    if (text) LocalFree(text);
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r' || result.back() == ' ' || result.back() == '.')) result.pop_back();
    return result;
}
template<class T> class Com {
public:
    Com() = default; ~Com() { reset(); }
    Com(Com&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}
    Com& operator=(Com&& other) noexcept { if (this != &other) { reset(); value_ = std::exchange(other.value_, nullptr); } return *this; }
    Com(const Com&) = delete; Com& operator=(const Com&) = delete;
    T** put() { reset(); return &value_; }
    void** putVoid() { return reinterpret_cast<void**>(put()); }
    T* get() const { return value_; }
    T* operator->() const { return value_; }
    explicit operator bool() const { return value_ != nullptr; }
    void reset() { if (value_) { value_->Release(); value_ = nullptr; } }
private:
    T* value_ = nullptr;
};
void comReady() { thread_local const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); (void)result; }
std::string base64(const unsigned char* data, size_t size) {
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result; result.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        const unsigned value = data[i] << 16 | (i + 1 < size ? data[i + 1] << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
        result += table[value >> 18 & 63]; result += table[value >> 12 & 63];
        result += i + 1 < size ? table[value >> 6 & 63] : '='; result += i + 2 < size ? table[value & 63] : '=';
    }
    return result;
}
HWND helperWindow();

struct Address { bool valid = false, secure = false; std::wstring host, path; INTERNET_PORT port = 0; };
Address crack(const std::string& url, bool websocket) {
    auto text = wide(url);
    if (websocket) { if (text.starts_with(L"wss://")) text = L"https://" + text.substr(6); else if (text.starts_with(L"ws://")) text = L"http://" + text.substr(5); else return {}; }
    URL_COMPONENTS parts{}; parts.dwStructSize = sizeof(parts);
    parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(text.c_str(), static_cast<DWORD>(text.size()), 0, &parts)) return {};
    Address result;
    result.valid = (parts.nScheme == INTERNET_SCHEME_HTTP || parts.nScheme == INTERNET_SCHEME_HTTPS) && parts.dwHostNameLength > 0;
    result.secure = parts.nScheme == INTERNET_SCHEME_HTTPS; result.port = parts.nPort;
    if (parts.lpszHostName) result.host.assign(parts.lpszHostName, parts.dwHostNameLength);
    if (parts.lpszUrlPath) result.path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.lpszExtraInfo) result.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (result.path.empty()) result.path = L"/";
    return result;
}
HINTERNET openSession(const std::wstring& host, double timeout) {
    // 로컬 서비스 요청이 WPAD 프록시 탐색을 기다리지 않게 한다.
    const bool local = host == L"127.0.0.1" || host == L"localhost" || host == L"[::1]" || host == L"::1";
    HINTERNET session = WinHttpOpen(L"KasaStudioNative", local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session) { const int limit = static_cast<int>(std::clamp(timeout * 1000, 1000.0, 600000.0)); WinHttpSetTimeouts(session, limit, limit, limit, limit); }
    return session;
}
DWORD statusCode(HINTERNET request) {
    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    return status;
}
struct HttpCall {
    std::mutex mutex; HINTERNET request = nullptr; bool cancelled = false, finished = false;
    // 동기 WinHTTP 호출은 다른 스레드에서 요청 핸들을 닫아야 멈춘다.
    void cancel() { std::lock_guard lock(mutex); if (!finished && !cancelled) { cancelled = true; if (request) WinHttpCloseHandle(request); request = nullptr; } }
};
Response perform(const std::shared_ptr<HttpCall>& call, const Address& address, const std::wstring& method, const std::string& body, const std::wstring& headers, double timeout) {
    Response result;
    HINTERNET session = openSession(address.host, timeout);
    HINTERNET connection = session ? WinHttpConnect(session, address.host.c_str(), address.port, 0) : nullptr;
    HINTERNET request = connection ? WinHttpOpenRequest(connection, method.c_str(), address.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, address.secure ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    bool ok = request != nullptr;
    { std::lock_guard lock(call->mutex); if (call->cancelled) { if (request) WinHttpCloseHandle(request); request = nullptr; ok = false; } call->request = request; }
    ok = ok && (headers.empty() || WinHttpAddRequestHeaders(request, headers.c_str(), static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE));
    ok = ok && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()), static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
    ok = ok && WinHttpReceiveResponse(request, nullptr);
    if (ok) {
        result.status = static_cast<int>(statusCode(request));
        for (;;) {
            DWORD available = 0, read = 0;
            if (!WinHttpQueryDataAvailable(request, &available)) { ok = false; break; }
            if (!available) break;
            const auto offset = result.body.size(); result.body.resize(offset + available);
            if (!WinHttpReadData(request, result.body.data() + offset, available, &read)) { ok = false; break; }
            result.body.resize(offset + read);
            if (!read) break;
        }
    }
    const DWORD failure = ok ? 0 : GetLastError();
    bool cancelled;
    { std::lock_guard lock(call->mutex); call->finished = true; cancelled = call->cancelled; if (call->request) WinHttpCloseHandle(call->request); call->request = nullptr; }
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    if (!ok) result.error = cancelled ? "요청을 취소했어요." : failure == ERROR_WINHTTP_TIMEOUT ? "서버 응답 시간이 초과됐어요." : systemMessage(failure);
    return result;
}
}

static thread_local const std::atomic<bool>* requestCancelled = nullptr;
void setRequestCancellation(const std::atomic<bool>* cancelled) { requestCancelled = cancelled; }
Response request(const std::string& url, const std::string& method, const std::string& body, const std::map<std::string, std::string>& headers, double timeout) {
    if (requestCancelled && *requestCancelled) return {0, "", "요청을 취소했어요."};
    const auto address = crack(url, false);
    if (!address.valid) return {0, "", "서버 주소를 확인해 주세요."};
    std::wstring headerText; for (const auto& [key, value] : headers) headerText += wide(key) + L": " + wide(value) + L"\r\n";
    auto call = std::make_shared<HttpCall>();
    auto promise = std::make_shared<std::promise<Response>>();
    auto future = promise->get_future();
    std::thread([call, promise, address, verb = wide(method), body, headerText, timeout] { promise->set_value(perform(call, address, verb, body, headerText, timeout)); }).detach();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>((timeout + 1) * 1000));
    while (future.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) {
        if (requestCancelled && *requestCancelled) { call->cancel(); return {0, "", "요청을 취소했어요."}; }
        if (std::chrono::steady_clock::now() > deadline) { call->cancel(); return {0, "", "서버 응답 시간이 초과됐어요."}; }
    }
    return future.get();
}

struct Socket::Impl : std::enable_shared_from_this<Socket::Impl> {
    std::mutex mutex;
    HINTERNET upgrade = nullptr, socket = nullptr;
    bool open = false;
    std::atomic<bool> alive {true};
    std::vector<std::string> pending;
    std::function<void(std::string)> message, error;
    void fail(const std::string& text) { if (alive.exchange(false) && error) error(text); }
    void run(const std::string& url, const std::wstring& protocol) {
        const auto address = crack(url, true);
        if (!address.valid) { fail("서버 주소를 확인해 주세요."); return; }
        HINTERNET session = openSession(address.host, 15);
        HINTERNET connection = session ? WinHttpConnect(session, address.host.c_str(), address.port, 0) : nullptr;
        HINTERNET request = connection ? WinHttpOpenRequest(connection, L"GET", address.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, address.secure ? WINHTTP_FLAG_SECURE : 0) : nullptr;
        { std::lock_guard lock(mutex); if (!alive && request) { WinHttpCloseHandle(request); request = nullptr; } upgrade = request; }
        bool ok = request && WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0);
        if (ok && !protocol.empty()) ok = WinHttpAddRequestHeaders(request, (L"Sec-WebSocket-Protocol: " + protocol).c_str(), static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
        ok = ok && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr);
        DWORD failure = ok ? 0 : GetLastError(), status = ok ? statusCode(request) : 0;
        HINTERNET ws = ok && status == 101 ? WinHttpWebSocketCompleteUpgrade(request, 0) : nullptr;
        if (ok && status == 101 && !ws) failure = GetLastError();
        DWORD flushFailure = NO_ERROR;
        {
            std::lock_guard lock(mutex);
            if (upgrade) { WinHttpCloseHandle(upgrade); upgrade = nullptr; }
            if (ws && alive) {
                socket = ws;
                for (const auto& text : pending) if (flushFailure == NO_ERROR) flushFailure = WinHttpWebSocketSend(ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, const_cast<char*>(text.data()), static_cast<DWORD>(text.size()));
                pending.clear(); open = true;
            } else if (ws) { WinHttpCloseHandle(ws); ws = nullptr; }
        }
        if (!ws) fail(status && status != 101 ? "웹소켓 연결이 거부됐어요. (HTTP " + std::to_string(status) + ")" : systemMessage(failure));
        else if (flushFailure != NO_ERROR) fail(systemMessage(flushFailure));
        else {
            std::vector<char> buffer(65536); std::string frame;
            for (;;) {
                DWORD read = 0; WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
                const DWORD result = WinHttpWebSocketReceive(ws, buffer.data(), static_cast<DWORD>(buffer.size()), &read, &type);
                if (result != NO_ERROR) { fail(systemMessage(result)); break; }
                if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) { fail("서버가 연결을 닫았어요."); break; }
                frame.append(buffer.data(), read);
                if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE) {
                    if (frame.size() > 32u * 1024 * 1024) { fail("웹소켓 메시지가 너무 커요."); break; }
                    continue;
                }
                if (!alive) break;
                if (message) message(std::move(frame));
                frame.clear();
            }
            std::lock_guard lock(mutex); open = false;
            if (socket) { WinHttpCloseHandle(socket); socket = nullptr; }
        }
        if (connection) WinHttpCloseHandle(connection);
        if (session) WinHttpCloseHandle(session);
    }
};
Socket::Socket() = default;
Socket::~Socket() { close(); }
void Socket::connect(const std::string& url, std::function<void(std::string)> message, std::function<void(std::string)> error, const std::string& protocol) {
    close(); impl_ = std::make_shared<Impl>(); impl_->message = std::move(message); impl_->error = std::move(error);
    std::thread([self = impl_, url, protocol = wide(protocol)] { self->run(url, protocol); }).detach();
}
void Socket::send(const std::string& text) {
    if (!impl_ || !impl_->alive) return;
    auto self = impl_; DWORD result = NO_ERROR;
    {
        std::lock_guard lock(self->mutex);
        if (!self->open) { if (self->pending.size() < 64) self->pending.push_back(text); return; }
        result = WinHttpWebSocketSend(self->socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, const_cast<char*>(text.data()), static_cast<DWORD>(text.size()));
    }
    if (result != NO_ERROR) self->fail(systemMessage(result));
}
void Socket::close() {
    if (!impl_) return;
    auto self = std::move(impl_); self->alive = false;
    std::lock_guard lock(self->mutex); self->open = false;
    // 닫기 프레임 교환은 망이 끊겼을 때 주 스레드를 붙잡으므로 핸들을 바로 닫는다.
    if (self->socket) { WinHttpCloseHandle(self->socket); self->socket = nullptr; }
    if (self->upgrade) { WinHttpCloseHandle(self->upgrade); self->upgrade = nullptr; }
}

namespace {
Com<IWICImagingFactory> imaging() {
    comReady(); Com<IWICImagingFactory> factory;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, factory.putVoid());
    return factory;
}
Image decode(IWICImagingFactory* factory, IWICBitmapDecoder* decoder, int limit, UINT maximum) {
    Image out; Com<IWICBitmapFrameDecode> frame; Com<IWICFormatConverter> converter;
    if (FAILED(decoder->GetFrame(0, frame.put())) || FAILED(factory->CreateFormatConverter(converter.put()))) return out;
    // 아바타 텍스처와 UI 합성이 맥과 같이 프리멀티플라이드 알파를 기대한다.
    if (FAILED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return out;
    UINT width = 0, height = 0; converter->GetSize(&width, &height);
    if (!width || !height) return out;
    out.width = static_cast<int>(width); out.height = static_cast<int>(height);
    if (maximum && (width > maximum || height > maximum)) return out;
    IWICBitmapSource* source = converter.get(); Com<IWICBitmapScaler> scaler;
    if (limit > 0 && std::max(width, height) > static_cast<UINT>(limit)) {
        const double scale = limit / static_cast<double>(std::max(width, height));
        width = std::max(1u, static_cast<UINT>(std::lround(width * scale))); height = std::max(1u, static_cast<UINT>(std::lround(height * scale)));
        if (FAILED(factory->CreateBitmapScaler(scaler.put())) || FAILED(scaler->Initialize(converter.get(), width, height, WICBitmapInterpolationModeFant))) return {};
        source = scaler.get(); out.width = static_cast<int>(width); out.height = static_cast<int>(height);
    }
    out.rgba.resize(static_cast<size_t>(width) * height * 4);
    if (FAILED(source->CopyPixels(nullptr, width * 4, static_cast<UINT>(out.rgba.size()), out.rgba.data()))) return {};
    return out;
}
}
Image loadImage(const std::string& path, int limit) {
    auto factory = imaging(); Com<IWICBitmapDecoder> decoder;
    if (!factory || FAILED(factory->CreateDecoderFromFilename(wide(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put()))) return {};
    return decode(factory.get(), decoder.get(), limit, 0);
}
Image loadImageBase64(const std::string& source) {
    const auto comma = source.find(','); const auto text = comma == std::string::npos ? source : source.substr(comma + 1);
    DWORD size = 0;
    if (!CryptStringToBinaryA(text.data(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64, nullptr, &size, nullptr, nullptr) || !size) return {};
    std::vector<BYTE> bytes(size);
    if (!CryptStringToBinaryA(text.data(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64, bytes.data(), &size, nullptr, nullptr)) return {};
    auto factory = imaging(); Com<IWICStream> stream; Com<IWICBitmapDecoder> decoder;
    if (!factory || FAILED(factory->CreateStream(stream.put())) || FAILED(stream->InitializeFromMemory(bytes.data(), size))) return {};
    if (FAILED(factory->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()))) return {};
    return decode(factory.get(), decoder.get(), 0, 2048);
}
bool writePng(const std::string& path, int width, int height, const unsigned char* rgba) {
    auto factory = imaging(); if (!factory) return false;
    Com<IWICBitmap> bitmap; Com<IWICStream> stream; Com<IWICBitmapEncoder> encoder; Com<IWICBitmapFrameEncode> frame; Com<IWICFormatConverter> converter;
    const UINT stride = static_cast<UINT>(width) * 4;
    if (FAILED(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPRGBA, stride, stride * height, const_cast<BYTE*>(rgba), bitmap.put()))) return false;
    if (FAILED(factory->CreateStream(stream.put())) || FAILED(stream->InitializeFromFilename(wide(path).c_str(), GENERIC_WRITE))) return false;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) || FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache))) return false;
    if (FAILED(encoder->CreateNewFrame(frame.put(), nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(width, height))) return false;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppRGBA;
    if (FAILED(frame->SetPixelFormat(&format)) || FAILED(factory->CreateFormatConverter(converter.put()))) return false;
    if (FAILED(converter->Initialize(bitmap.get(), format, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    return SUCCEEDED(frame->WriteSource(converter.get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
Image qrImage(const std::string& text) {
    Image result;
    try {
        const auto code = qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int border = 2, modules = code.getSize() + border * 2, scale = std::max(1, 240 / modules);
        result.width = result.height = modules * scale;
        result.rgba.assign(static_cast<size_t>(result.width) * result.height * 4, 255);
        for (int y = 0; y < result.height; ++y) for (int x = 0; x < result.width; ++x)
            if (code.getModule(x / scale - border, y / scale - border)) { auto* pixel = &result.rgba[(static_cast<size_t>(y) * result.width + x) * 4]; pixel[0] = pixel[1] = pixel[2] = 0; }
    } catch (...) { return {}; }
    return result;
}
std::string resources() {
    std::wstring path(MAX_PATH, L'\0'); DWORD size;
    while ((size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()))) == path.size()) path.resize(path.size() * 2);
    path.resize(size);
    return narrow((std::filesystem::path(path).parent_path() / L"Resources").wstring());
}
std::string dataDirectory() {
    if (const wchar_t* value = _wgetenv(L"KASA_STUDIO_NATIVE_DATA")) return narrow(value);
    PWSTR folder = nullptr; std::string result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &folder))) result = narrow(std::wstring(folder) + L"\\Kasa Studio Native");
    CoTaskMemFree(folder);
    return result;
}
std::string pickFile(const std::string& title, const std::vector<std::string>& extensions) {
    std::wstring patterns; for (const auto& extension : extensions) { if (!patterns.empty()) patterns += L';'; patterns += L"*." + wide(extension); }
    std::wstring filter = L"지원 파일 (" + patterns + L")"; filter += L'\0'; filter += patterns; filter += L'\0'; filter += L'\0';
    std::wstring file(32768, L'\0'); const auto heading = wide(title);
    OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = filter.c_str(); dialog.lpstrFile = file.data(); dialog.nMaxFile = static_cast<DWORD>(file.size()); dialog.lpstrTitle = heading.c_str();
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&dialog)) return "";
    return narrow(file.c_str());
}
void copyText(const std::string& text) {
    const auto value = wide(text);
    // 소유 창 없이 비운 클립보드에는 SetClipboardData가 실패한다.
    if (!OpenClipboard(helperWindow())) return;
    EmptyClipboard();
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (value.size() + 1) * sizeof(wchar_t))) {
        auto* target = static_cast<wchar_t*>(GlobalLock(memory));
        std::copy(value.begin(), value.end(), target); target[value.size()] = L'\0'; GlobalUnlock(memory);
        if (!SetClipboardData(CF_UNICODETEXT, memory)) GlobalFree(memory);
    }
    CloseClipboard();
}
void openUrl(const std::string& url) { if (url.starts_with("https://")) { comReady(); ShellExecuteW(nullptr, L"open", wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); } }
bool launch(const std::string& file) {
    std::wstring command = L"cmd.exe /d /c \"\"" + wide(file) + L"\"\"";
    STARTUPINFOW startup{}; startup.cb = sizeof(startup); PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &startup, &process)) return false;
    CloseHandle(process.hThread); CloseHandle(process.hProcess); return true;
}
// Windows의 마이크 허용은 띄운 앱별이 아니라 데스크톱 앱 전체 스위치라 여기서 물을 것이 없다.
void requestMicrophone(std::function<void(bool)> done) { done(true); }
std::string sha256Base64(const std::string& text) {
    BCRYPT_ALG_HANDLE algorithm = nullptr; BCRYPT_HASH_HANDLE hash = nullptr; unsigned char digest[32] = {};
    bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0));
    ok = ok && BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0));
    ok = ok && BCRYPT_SUCCESS(BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())), static_cast<ULONG>(text.size()), 0));
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!ok) throw std::runtime_error("OBS 인증값을 만들 수 없어요.");
    return base64(digest, sizeof(digest));
}
std::string randomToken() {
    unsigned char bytes[24];
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) throw std::runtime_error("연결 토큰을 만들 수 없어요.");
    static const char* hex = "0123456789abcdef"; std::string result; result.reserve(48);
    for (auto byte : bytes) { result += hex[byte >> 4]; result += hex[byte & 15]; } return result;
}
std::string hostName() {
    wchar_t name[256]; DWORD size = 256;
    return GetComputerNameExW(ComputerNamePhysicalDnsHostname, name, &size) && size ? narrow(std::wstring(name, size)) : "Windows PC";
}

struct ServiceAdvertiser::Impl {
    std::mutex mutex;
    std::function<void(std::string)> status;
    PDNS_SERVICE_INSTANCE instance = nullptr;
    DNS_SERVICE_REGISTER_REQUEST request{};
    DNS_SERVICE_CANCEL cancel{};
    HANDLE settled = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    enum class Phase { Idle, Registering, Registered, Removing } phase = Phase::Idle;
    ~Impl() { if (instance) DnsServiceFreeInstance(instance); if (settled) CloseHandle(settled); }
    static VOID WINAPI completed(DWORD result, PVOID context, PDNS_SERVICE_INSTANCE returned) {
        auto* self = static_cast<Impl*>(context);
        if (returned) DnsServiceFreeInstance(returned);
        std::function<void(std::string)> report; std::string message;
        {
            std::lock_guard lock(self->mutex);
            if (self->phase == Phase::Registering) {
                self->phase = result == ERROR_SUCCESS ? Phase::Registered : Phase::Idle; report = self->status;
                if (result != ERROR_SUCCESS) message = "로컬 네트워크 알림을 시작하지 못했어요. 네트워크 프로필이 「개인」인지 확인해 주세요. (" + systemMessage(result) + ")";
            } else self->phase = Phase::Idle;
        }
        if (report && result != ERROR_CANCELLED) report(message);
        SetEvent(self->settled);
    }
};
ServiceAdvertiser::ServiceAdvertiser() : impl_(std::make_shared<Impl>()) {}
ServiceAdvertiser::~ServiceAdvertiser() { stop(); }
void ServiceAdvertiser::publish(const std::string& type, const std::string& name, int port, const std::string& ipv4, const std::map<std::string, std::string>& txt, std::function<void(std::string)> status) {
    stop();
    auto self = impl_;
    auto title = wide(name); if (title.size() > 50) title.resize(50);
    const auto service = title + L"." + wide(type) + L".local";
    const auto host = wide(hostName()) + L".local";
    IP4_ADDRESS address = 0; unsigned parts[4];
    const bool hasAddress = std::sscanf(ipv4.c_str(), "%u.%u.%u.%u", &parts[0], &parts[1], &parts[2], &parts[3]) == 4 && std::all_of(parts, parts + 4, [](unsigned part) { return part < 256; });
    if (hasAddress) { const unsigned char bytes[4] = {static_cast<unsigned char>(parts[0]), static_cast<unsigned char>(parts[1]), static_cast<unsigned char>(parts[2]), static_cast<unsigned char>(parts[3])}; std::memcpy(&address, bytes, 4); }
    std::vector<std::wstring> keys, values; for (const auto& [key, value] : txt) { keys.push_back(wide(key)); values.push_back(wide(value)); }
    std::vector<PCWSTR> keyPointers, valuePointers;
    for (size_t i = 0; i < keys.size(); ++i) { keyPointers.push_back(keys[i].c_str()); valuePointers.push_back(values[i].c_str()); }
    std::lock_guard lock(self->mutex);
    self->status = std::move(status);
    self->instance = DnsServiceConstructInstance(service.c_str(), host.c_str(), hasAddress ? &address : nullptr, nullptr, static_cast<WORD>(port), 0, 0, static_cast<DWORD>(keys.size()), keyPointers.data(), valuePointers.data());
    if (!self->instance) { if (self->status) self->status("로컬 네트워크 알림 정보를 만들 수 없어요."); return; }
    self->request = {}; self->request.Version = DNS_QUERY_REQUEST_VERSION1; self->request.pServiceInstance = self->instance;
    self->request.pRegisterCompletionCallback = &Impl::completed; self->request.pQueryContext = self.get();
    self->cancel = {}; ResetEvent(self->settled); self->phase = Impl::Phase::Registering;
    const DWORD result = DnsServiceRegister(&self->request, &self->cancel);
    if (result != DNS_REQUEST_PENDING) { self->phase = Impl::Phase::Idle; if (self->status) self->status("로컬 네트워크 알림을 시작하지 못했어요. (" + systemMessage(result) + ")"); }
}
void ServiceAdvertiser::stop() {
    auto self = impl_; bool wait = false;
    {
        std::lock_guard lock(self->mutex);
        if (self->phase == Impl::Phase::Registering) { ResetEvent(self->settled); wait = DnsServiceRegisterCancel(&self->cancel) == ERROR_SUCCESS; }
        else if (self->phase == Impl::Phase::Registered) { ResetEvent(self->settled); self->phase = Impl::Phase::Removing; wait = DnsServiceDeRegister(&self->request, nullptr) == DNS_REQUEST_PENDING; if (!wait) self->phase = Impl::Phase::Idle; }
    }
    // 등록 해제 콜백이 끝나기 전에 인스턴스를 풀면 시스템 스레드가 해제된 메모리를 읽는다.
    if (wait) WaitForSingleObject(self->settled, 3000);
    std::lock_guard lock(self->mutex);
    self->phase = Impl::Phase::Idle; self->status = nullptr;
    if (self->instance) { DnsServiceFreeInstance(self->instance); self->instance = nullptr; }
}

namespace {
constexpr UINT trayMessage = WM_APP + 1;
NOTIFYICONDATAW tray{};
std::function<void(int)> trayAction;
HICON appIcon(int size) {
    if (auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), L"GLFW_ICON", IMAGE_ICON, size, size, 0))) return icon;
    return LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
}
void showTrayMenu(HWND window) {
    HMENU menu = CreatePopupMenu();
    const wchar_t* labels[] = {L"작업실 열기", L"펫 클릭 통과 해제", L"펫 숨기기", L"종료"};
    for (UINT i = 0; i < 4; ++i) AppendMenuW(menu, MF_STRING, i + 1, labels[i]);
    POINT point; GetCursorPos(&point);
    // 메뉴 밖을 눌러 닫히게 하려면 숨은 창이 전경에 있어야 한다.
    SetForegroundWindow(window);
    const int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
    PostMessageW(window, WM_NULL, 0, 0); DestroyMenu(menu);
    if (chosen > 0 && trayAction) trayAction(chosen - 1);
}
LRESULT CALLBACK helperProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    static const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (message == trayMessage && (lParam == WM_LBUTTONUP || lParam == WM_RBUTTONUP)) { showTrayMenu(window); return 0; }
    if (message == taskbarCreated && tray.cbSize) { Shell_NotifyIconW(NIM_ADD, &tray); return 0; }
    return DefWindowProcW(window, message, wParam, lParam);
}
HWND helperWindow() {
    static HWND window = [] {
        WNDCLASSW type{}; type.lpfnWndProc = helperProcedure; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"KasaStudioNativeHelper";
        RegisterClassW(&type);
        return CreateWindowExW(WS_EX_TOOLWINDOW, type.lpszClassName, L"Kasa Studio", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, type.hInstance, nullptr);
    }();
    return window;
}
LRESULT CALLBACK captionProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(window, message, wParam, lParam);
}
bool paintCaption(HWND caption, const std::wstring& text, int width, int height) {
    HDC screen = GetDC(nullptr); HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr; HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bitmap) {
        auto previous = SelectObject(memory, bitmap);
        auto* pixels = static_cast<uint32_t*>(bits); std::fill_n(pixels, static_cast<size_t>(width) * height, 0xFFFAFAFAu);
        static HFONT font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Malgun Gothic");
        auto previousFont = SelectObject(memory, font); SetBkMode(memory, TRANSPARENT); SetTextColor(memory, RGB(28, 28, 30));
        RECT area{10, 6, width - 10, height - 6};
        DrawTextW(memory, text.c_str(), -1, &area, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
        // GDI는 알파를 쓰지 않으므로 둥근 모서리 덮개를 직접 프리멀티플라이드 알파로 만든다.
        constexpr float radius = 10;
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            const float px = x + .5f, py = y + .5f, cx = std::clamp(px, radius, width - radius), cy = std::clamp(py, radius, height - radius);
            const float coverage = std::clamp(radius - std::hypot(px - cx, py - cy) + .5f, 0.f, 1.f);
            auto& pixel = pixels[static_cast<size_t>(y) * width + x];
            const auto channel = [&](int shift) { return static_cast<uint32_t>(std::lround(((pixel >> shift) & 255) * coverage)) << shift; };
            pixel = channel(0) | channel(8) | channel(16) | static_cast<uint32_t>(std::lround(255 * coverage)) << 24;
        }
        POINT origin{0, 0}; SIZE size{width, height}; BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        ok = UpdateLayeredWindow(caption, screen, nullptr, &size, memory, &origin, 0, &blend, ULW_ALPHA);
        SelectObject(memory, previousFont); SelectObject(memory, previous); DeleteObject(bitmap);
    }
    DeleteDC(memory); ReleaseDC(nullptr, screen);
    return ok;
}
}
void configurePet(GLFWwindow* window) {
    HWND native = glfwGetWin32Window(window);
    SetWindowLongPtrW(native, GWL_EXSTYLE, (GetWindowLongPtrW(native, GWL_EXSTYLE) | WS_EX_TOOLWINDOW) & ~WS_EX_APPWINDOW);
}
void petCaption(GLFWwindow* window, const std::string& text) {
    static const wchar_t* type = L"KasaStudioNativeCaption";
    static const bool registered = [] { WNDCLASSW value{}; value.lpfnWndProc = captionProcedure; value.hInstance = GetModuleHandleW(nullptr); value.lpszClassName = type; return RegisterClassW(&value) != 0; }();
    if (!registered) return;
    HWND parent = glfwGetWin32Window(window);
    auto caption = static_cast<HWND>(GetPropW(parent, type));
    if (!caption) {
        // 레이어드 자식 창은 Windows 8 이상 매니페스트가 있어야 만들어진다.
        caption = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, type, L"", WS_CHILD, 0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!caption) return;
        SetPropW(parent, type, caption);
    }
    static std::wstring shown; static int shownWidth = 0;
    if (text.empty()) { if (IsWindowVisible(caption)) ShowWindow(caption, SW_HIDE); shown.clear(); return; }
    RECT client; GetClientRect(parent, &client);
    const int width = std::max(40, static_cast<int>(client.right) - 36), height = 86;
    const auto value = wide(text);
    if (value == shown && width == shownWidth && IsWindowVisible(caption)) return;
    SetWindowPos(caption, HWND_TOP, 18, 24, width, height, SWP_NOACTIVATE);
    if (!paintCaption(caption, value, width, height)) return;
    shown = value; shownWidth = width;
    ShowWindow(caption, SW_SHOWNOACTIVATE);
}
void installMenu(std::function<void(int)> action) {
    trayAction = std::move(action);
    tray = {}; tray.cbSize = sizeof(tray); tray.hWnd = helperWindow(); tray.uID = 1; tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    tray.uCallbackMessage = trayMessage; tray.hIcon = appIcon(GetSystemMetrics(SM_CXSMICON));
    lstrcpynW(tray.szTip, L"Kasa Studio", static_cast<int>(std::size(tray.szTip)));
    Shell_NotifyIconW(NIM_ADD, &tray);
}
void removeMenu() { if (tray.cbSize) Shell_NotifyIconW(NIM_DELETE, &tray); tray = {}; trayAction = nullptr; }
void clickThrough(GLFWwindow* window, bool enabled) {
    HWND native = glfwGetWin32Window(window);
    const auto style = GetWindowLongPtrW(native, GWL_EXSTYLE);
    if (enabled) {
        SetWindowLongPtrW(native, GWL_EXSTYLE, style | WS_EX_LAYERED | WS_EX_TRANSPARENT);
        // 속성 없는 레이어드 창은 그려지지 않으므로 불투명도 255를 명시한다.
        SetLayeredWindowAttributes(native, 0, 255, LWA_ALPHA);
    } else SetWindowLongPtrW(native, GWL_EXSTYLE, style & ~(WS_EX_LAYERED | WS_EX_TRANSPARENT));
}
void globalMouse(double& x, double& y) { POINT point{}; GetCursorPos(&point); x = point.x; y = point.y; }
double residentMegabytes() {
    PROCESS_MEMORY_COUNTERS_EX counters{}; counters.cb = sizeof(counters);
    return GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)) ? counters.WorkingSetSize / 1048576.0 : 0;
}
double footprintMegabytes() {
    PROCESS_MEMORY_COUNTERS_EX counters{}; counters.cb = sizeof(counters);
    return GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)) ? counters.PrivateUsage / 1048576.0 : 0;
}
void drainEvents() {}

struct Microphone::Impl {
    HWAVEIN device = nullptr; HANDLE ready = nullptr; std::thread worker;
    std::array<WAVEHDR, 4> headers{}; std::array<std::array<short, 512>, 4> buffers{};
    std::atomic<bool> running {false}; std::atomic<float> rms {0};
    mutable std::mutex mutex; std::string failure;
};
Microphone::Microphone() : impl_(std::make_shared<Impl>()) {}
Microphone::~Microphone() { stop(); }
void Microphone::start() {
    auto self = impl_; if (self->running) return;
    { std::lock_guard lock(self->mutex); self->failure.clear(); }
    WAVEFORMATEX format{}; format.wFormatTag = WAVE_FORMAT_PCM; format.nChannels = 1; format.nSamplesPerSec = 16000; format.wBitsPerSample = 16; format.nBlockAlign = 2; format.nAvgBytesPerSec = 32000;
    self->ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!self->ready || waveInGetNumDevs() == 0 || waveInOpen(&self->device, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(self->ready), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        if (self->ready) CloseHandle(self->ready);
        self->ready = nullptr; self->device = nullptr;
        std::lock_guard lock(self->mutex); self->failure = "사용 가능한 마이크가 없어요. Windows 설정의 마이크 개인 정보 보호도 확인해 주세요."; return;
    }
    for (size_t i = 0; i < self->headers.size(); ++i) {
        auto& header = self->headers[i]; header = {}; header.lpData = reinterpret_cast<LPSTR>(self->buffers[i].data()); header.dwBufferLength = sizeof(self->buffers[i]);
        waveInPrepareHeader(self->device, &header, sizeof(header)); waveInAddBuffer(self->device, &header, sizeof(header));
    }
    self->running = true; waveInStart(self->device);
    self->worker = std::thread([self] {
        while (self->running) {
            WaitForSingleObject(self->ready, 100);
            for (auto& header : self->headers) {
                if (!(header.dwFlags & WHDR_DONE)) continue;
                const auto count = header.dwBytesRecorded / sizeof(short);
                if (count) {
                    const auto* samples = reinterpret_cast<const short*>(header.lpData); double sum = 0;
                    for (DWORD i = 0; i < count; ++i) { const double value = samples[i] / 32768.0; sum += value * value; }
                    self->rms = std::clamp(static_cast<float>((std::sqrt(sum / count) - .008) * 12), 0.f, 1.f);
                }
                header.dwFlags &= ~WHDR_DONE;
                if (self->running) waveInAddBuffer(self->device, &header, sizeof(header));
            }
        }
    });
}
void Microphone::stop() {
    auto self = impl_; self->running = false;
    if (self->worker.joinable()) self->worker.join();
    if (self->device) {
        waveInReset(self->device);
        for (auto& header : self->headers) if (header.dwFlags & WHDR_PREPARED) waveInUnprepareHeader(self->device, &header, sizeof(header));
        waveInClose(self->device); self->device = nullptr;
    }
    if (self->ready) { CloseHandle(self->ready); self->ready = nullptr; }
    self->rms = 0;
}
bool Microphone::active() const { return impl_->running; }
float Microphone::level() const { return impl_->rms; }
std::string Microphone::error() const { std::lock_guard lock(impl_->mutex); return impl_->failure; }

namespace {
ISpVoice* speech = nullptr;
ISpVoice* createVoice() {
    if (speech) return speech;
    comReady();
    if (FAILED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, reinterpret_cast<void**>(&speech)))) return speech = nullptr;
    Com<ISpObjectTokenCategory> category; Com<IEnumSpObjectTokens> tokens; Com<ISpObjectToken> token;
    if (SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory, category.putVoid())) && SUCCEEDED(category->SetId(SPCAT_VOICES, FALSE))
        && SUCCEEDED(category->EnumTokens(L"Language=412", nullptr, tokens.put())) && tokens->Next(1, token.put(), nullptr) == S_OK) speech->SetVoice(token.get());
    return speech;
}
}
void speak(const std::string& text) { if (auto* voice = createVoice()) voice->Speak(wide(text).c_str(), SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, nullptr); }
void stopSpeech() { if (speech) speech->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr); }
bool speaking() { SPVOICESTATUS status{}; return speech && SUCCEEDED(speech->GetStatus(&status, nullptr)) && status.dwRunningState == SPRS_IS_SPEAKING; }
}
