// Focused process-loopback integration bench. Reuse the existing WAV,
// endpoint-loopback, and analysis helpers without changing audio_bench.cpp.
#define wmain audio_bench_legacy_wmain
#include "audio_bench.cpp"
#undef wmain

static bool runToneChild(const std::wstring& endpointName, int hz, int durationSeconds) {
    auto endpoints = eq::enumerate();
    std::vector<eq::Endpoint> matches;
    for (const auto& e : endpoints) if (!e.capture && e.name == endpointName) matches.push_back(e);
    if (matches.size() != 1) return false;
    ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> device; ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en));
    if (SUCCEEDED(hr)) hr = en->GetDevice(matches[0].id.c_str(), &device);
    if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
    WAVEFORMATEX format{WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 48000 * 8, 8, 32, 0};
    GUID session{};
    CoCreateGuid(&session);
    if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_NOPERSIST | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        200000, 0, &format, &session);
    UINT capacity = 0;
    if (SUCCEEDED(hr)) hr = client->GetBufferSize(&capacity);
    if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
    if (SUCCEEDED(hr)) hr = client->Start();
    if (FAILED(hr)) { std::cerr << "Tone render HRESULT 0x" << std::hex << hr << "\n"; return false; }
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(std::clamp(durationSeconds, 1, 120));
    uint64_t phase = 0;
    while (std::chrono::steady_clock::now() < until) {
        UINT padding = 0;
        if (FAILED(client->GetCurrentPadding(&padding))) break;
        const UINT count = capacity - padding;
        if (count) {
            BYTE* bytes = nullptr;
            if (FAILED(render->GetBuffer(count, &bytes))) break;
            auto* out = reinterpret_cast<Sample*>(bytes);
            for (UINT i = 0; i < count; ++i, ++phase) {
                const float x = static_cast<float>(.002 * std::sin(6.283185307179586 * hz * double(phase) / 48000.0));
                out[i] = {x, x};
            }
            render->ReleaseBuffer(count, 0);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    client->Stop(); return true;
}

static std::wstring quoteArg(const std::wstring& s) { return L"\"" + s + L"\""; }
static bool launchTone(const std::wstring& exe, const std::wstring& output, int hz, int durationSeconds, PROCESS_INFORMATION& pi) {
    std::wstring command = quoteArg(exe) + L" --tone " + quoteArg(output) + L" " +
        std::to_wstring(hz) + L" " + std::to_wstring(durationSeconds);
    STARTUPINFOW si{}; si.cb = sizeof(si);
    return CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, nullptr, &si, &pi) != FALSE;
}

struct ToneProcess {
    PROCESS_INFORMATION pi{};
    ~ToneProcess(){
        if(!pi.hProcess)return;
        if(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT)TerminateProcess(pi.hProcess,0);
        CloseHandle(pi.hProcess);CloseHandle(pi.hThread);
    }
};

using Levels = std::array<double,2>;
static Levels levels(const std::vector<Sample>& pcm) {
    return {toneAmplitude(pcm,500),toneAmplitude(pcm,1000)};
}
static bool measureBus(eq::Audio& audio, const fs::path& path, int bus, Levels& result) {
    if (!audio.record(path.wstring(),bus)) return false;
    Sleep(1150);
    audio.stopRecord();
    std::vector<Sample> pcm;
    if (!readWav(path,pcm)) return false;
    result=levels(pcm);
    return true;
}
static bool measureEndpoint(const std::wstring& endpoint, Levels& result) {
    LoopbackCapture loopback;
    if (!loopback.start(endpoint)) return false;
    Sleep(1150);
    loopback.stop();
    result=levels(loopback.samples());
    return SUCCEEDED(loopback.result());
}
static void writeLevels(std::ofstream& out, const char* key, const Levels& result) {
    out << "  \"" << key << "\": {\"500_hz\": " << result[0]
        << ", \"1000_hz\": " << result[1] << "},\n";
}
static int testSystem(const std::wstring& exe,const std::wstring& output,const fs::path& report){
    fs::create_directories(fs::absolute(report).parent_path());
    ToneProcess first,second;
    if(!launchTone(exe,output,500,20,first.pi)||!launchTone(exe,output,1000,20,second.pi))return 5;
    eq::Audio audio;
    eq::Connections routes;
    routes.allowInternalOnly=true;
    eq::Settings settings;
    settings.source[eq::SystemSource].send[3]=true;
    settings.source[3].send[4]=true;
    eq::prepare(settings);
    eq::SystemProcesses automatic{first.pi.dwProcessId,second.pi.dwProcessId};
    audio.setSystemProcesses(automatic);
    if(!audio.start(routes,settings))return 6;
    const auto wav=fs::absolute(report).parent_path()/L"system-bench.wav";
    Levels both{},remainder{},separate{},restored{};
    Sleep(1300);
    bool passed=measureBus(audio,wav,3,both);
    automatic[0]=0;
    audio.setSystemProcesses(automatic);
    audio.setProcessCapture(3,first.pi.dwProcessId);
    Sleep(850);
    passed=measureBus(audio,wav,3,remainder)&&passed;
    passed=measureBus(audio,wav,4,separate)&&passed;
    automatic[0]=first.pi.dwProcessId;
    audio.setProcessCapture(3,0);
    audio.setSystemProcesses(automatic);
    Sleep(850);
    passed=measureBus(audio,wav,3,restored)&&passed;
    passed=passed&&both[0]>.00025&&both[1]>.00025&&remainder[0]<both[0]*.08&&
        remainder[1]>both[1]*.7&&separate[0]>.00025&&separate[1]<separate[0]*.08&&
        restored[0]>both[0]*.7&&restored[1]>both[1]*.7;
    std::ofstream out(report);
    out<<"{\n";
    writeLevels(out,"system_both",both);writeLevels(out,"system_after_assignment",remainder);
    writeLevels(out,"individual",separate);writeLevels(out,"system_after_release",restored);
    out<<"  \"passed\": "<<(passed?"true":"false")<<"\n}\n";
    return out&&passed?0:10;
}
static int testOutputs(const wchar_t* physicalName,const wchar_t* renderName,
                       const wchar_t* captureName,const fs::path& report,bool sharePhysical) {
    static constexpr int testHz=6577;
    auto measureTestTone=[](const std::vector<Sample>& samples){
        // A secondary endpoint can run on another clock. Search the narrow
        // range covered by the engine's drift compensation in short windows.
        std::vector<double> peaks;
        constexpr size_t window=9600;
        for(size_t start=24000;start+window<=samples.size();start+=window){
            std::vector<Sample> block(samples.begin()+start,samples.begin()+start+window);
            double peak=0;
            for(int hz=testHz-20;hz<=testHz+20;hz+=2)peak=std::max(peak,toneAmplitude(block,hz,0));
            peaks.push_back(peak);
        }
        if(peaks.empty())return 0.0;
        std::sort(peaks.begin(),peaks.end());
        return peaks[peaks.size()/2];
    };
    const auto endpoints=eq::enumerate();
    const auto physical=exactDevices(endpoints,physicalName,false);
    const auto render=exactDevices(endpoints,renderName,false);
    const auto capture=exactDevices(endpoints,captureName,true);
    const bool virtualOnly=std::wstring(physicalName)==L"--internal";
    if((!virtualOnly&&physical.size()!=1)||render.size()!=1||capture.size()!=1)return 4;
    eq::Connections routes;
    routes.allowInternalOnly=true;
    if(!virtualOnly)routes.output[0]=physical[0].id;
    routes.output[3]=render[0].id;
    if(sharePhysical)routes.output[4]=routes.output[0];
    eq::Settings settings;
    settings.source[7].send[0]=!sharePhysical;
    settings.source[7].send[3]=true;
    settings.source[7].send[4]=sharePhysical;
    eq::prepare(settings);
    eq::Audio audio;
    std::vector<Sample> tone(48000*10);
    for(size_t i=0;i<tone.size();i++){
        const float sample=float(.006*std::sin(6.283185307179586*testHz*i/48000.0));
        tone[i]={sample,sample};
    }
    fs::create_directories(fs::absolute(report).parent_path());
    const auto wav=report.parent_path()/L"test-tone.wav";
    if(!writeWav(wav,tone)||!audio.play(wav.wstring()))return 7;
    LoopbackCapture playback,virtualPlayback,consumer;
    const bool physicalOpened=virtualOnly||playback.start(physical[0].id);
    const bool renderOpened=virtualPlayback.start(render[0].id);
    const bool consumerOpened=consumer.startCapture(capture[0].id);
    if(!audio.start(routes,settings)){
        std::wcerr<<audio.status()<<L'\n';return 6;
    }
    Sleep(3800);
    playback.stop();
    virtualPlayback.stop();
    consumer.stop();
    const auto active=audio.metrics();
    const auto rendered=measureTestTone(playback.samples());
    const auto received=measureTestTone(consumer.samples());
    const auto virtualTone=measureTestTone(virtualPlayback.samples());
    settings.source[7].send[3]=false;
    audio.update(settings);
    Sleep(350);
    LoopbackCapture cut,cutRender;
    const bool cutRenderOpened=cutRender.start(render[0].id);
    const bool cutOpened=cut.startCapture(capture[0].id);
    Sleep(1300);
    cut.stop();
    cutRender.stop();
    const auto cutMetrics=audio.metrics();
    const auto afterCut=measureTestTone(cut.samples());
    const auto afterCutRender=measureTestTone(cutRender.samples());
    const unsigned expected=virtualOnly?8u:sharePhysical?25u:9u;
    const bool passed=physicalOpened&&renderOpened&&consumerOpened&&cutOpened&&cutRenderOpened&&
        SUCCEEDED(playback.result())&&SUCCEEDED(consumer.result())&&SUCCEEDED(cut.result())&&
        (active.outputsMask&expected)==expected&&(virtualOnly||rendered>.00025)&&
        virtualTone>.00025&&received>.00008&&afterCut<received*.12&&cutMetrics.peak[eq::Sources+3]==0;
    std::ofstream out(report);
    out<<"{\"output_mask\":"<<active.outputsMask<<",\"physical_tone\":"<<rendered
       <<",\"virtual_render_tone\":"<<virtualTone<<",\"consumer_frames\":"<<consumer.samples().size()
       <<",\"captured_tone\":"<<received<<",\"captured_after_cut\":"<<afterCut
       <<",\"virtual_render_after_cut\":"<<afterCutRender
       <<",\"eq_bus_peak_before_cut\":"<<active.peak[eq::Sources+3]<<",\"eq_bus_peak_after_cut\":"<<cutMetrics.peak[eq::Sources+3]
       <<",\"capture_hresult\":"<<consumer.result()<<",\"status\":\""<<jsonEscape(audio.status())
       <<"\",\"passed\":"<<(passed?"true":"false")<<"}\n";
    return out&&passed?0:10;
}
int wmain(int argc, wchar_t** argv) {
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 3;
    struct ComScope { ~ComScope(){ CoUninitialize(); } } com;
    if (argc==5&&std::wstring(argv[1])==L"--tone")
        return runToneChild(argv[2],_wtoi(argv[3]),_wtoi(argv[4]))?0:2;
    if(argc==4&&std::wstring(argv[1])==L"--system")
        return testSystem(fs::absolute(argv[0]).wstring(),argv[2],argv[3]);
    if((argc==6||argc==7)&&std::wstring(argv[1])==L"--outputs")
        return testOutputs(argv[2],argv[3],argv[4],argv[5],argc==7);
    if (argc!=4) {
        std::wcerr << L"Usage: por_app_bench <A1 output name or --internal> <source output name> <report.json>\n";
        return 2;
    }
    const std::wstring a1Name=argv[1], secondaryName=argv[2];
    const bool internal=a1Name==L"--internal";
    const auto endpoints=eq::enumerate();
    const auto a1=exactDevices(endpoints,a1Name,false), secondary=exactDevices(endpoints,secondaryName,false);
    if(secondary.size()!=1||(!internal&&(a1.size()!=1||a1[0].id==secondary[0].id)))return 4;
    fs::path report=fs::absolute(argv[3]);
    fs::create_directories(report.parent_path());
    fs::create_directories(L"validation");
    ToneProcess tone3,tone4;
    const auto exe=fs::absolute(argv[0]).wstring();
    if (!launchTone(exe,secondaryName,500,20,tone3.pi)||
        !launchTone(exe,secondaryName,1000,20,tone4.pi))return 5;
    eq::Audio audio;
    eq::Connections c;
    c.allowInternalOnly=true;
    if(!internal)c.output[0]=a1[0].id;
    eq::Settings s;
    s.source[3].send[3]=true;
    s.source[4].send[4]=true;
    s.source[3].send[0]=s.source[4].send[0]=true;
    eq::prepare(s);
    audio.setProcessCapture(3,tone3.pi.dwProcessId);
    audio.setProcessCapture(4,tone4.pi.dwProcessId);
    audio.start(c,s);
    Sleep(2000);
    const auto metrics=audio.metrics();
    Levels strip3{},strip4{},both{},disabled{},restored{};
    bool passed=measureBus(audio,report.parent_path()/L"strip3.wav",3,strip3);
    passed=measureBus(audio,report.parent_path()/L"strip4.wav",4,strip4)&&passed;
    const bool isolated=strip3[0]>.00025&&strip3[1]<strip3[0]*.08&&
                        strip4[1]>.00025&&strip4[0]<strip4[1]*.08;
    if(!internal&&(metrics.outputsMask&1u)){
        bool measured=measureEndpoint(a1[0].id,both);
        auto cut=s;
        cut.source[3].send[0]=false;
        audio.update(cut);
        Sleep(200);
        measured=measureEndpoint(a1[0].id,disabled)&&measured;
        audio.update(s);
        Sleep(200);
        measured=measureEndpoint(a1[0].id,restored)&&measured;
        passed=passed&&measured&&both[0]>.00025&&both[1]>.00025&&
            disabled[0]<both[0]*.08&&disabled[1]>.75*both[1]&&
            restored[0]>.75*both[0]&&restored[0]<1.25*both[0]&&
            restored[1]>.75*both[1]&&restored[1]<1.25*both[1];
    }else if(!internal)passed=false;
    const auto status=audio.status();
    const auto result3=audio.processCaptureResult(3),result4=audio.processCaptureResult(4);
    audio.stop();
    std::ofstream out(report,std::ios::binary|std::ios::trunc);
    out << std::fixed << std::setprecision(8)
        << "{\n  \"a1\": \"" << jsonEscape(a1Name) << "\",\n"
        << "  \"source_output\": \"" << jsonEscape(secondaryName) << "\",\n"
        << "  \"pids\": [" << tone3.pi.dwProcessId << ", " << tone4.pi.dwProcessId << "],\n"
        << "  \"frames\": [" << metrics.capturedFrames[3] << ", " << metrics.capturedFrames[4] << "],\n"
        << "  \"peaks\": [" << metrics.peak[3] << ", " << metrics.peak[4] << "],\n"
        << "  \"capture_hresult\": [" << result3 << ", " << result4 << "],\n";
    writeLevels(out,"b1_strip3",strip3);writeLevels(out,"b2_strip4",strip4);
    writeLevels(out,"a1_both",both);writeLevels(out,"a1_cut_strip3",disabled);writeLevels(out,"a1_restored",restored);
    out << "  \"status\": \"" << jsonEscape(status) << "\",\n"
        << "  \"passed\": " << (passed&&isolated?"true":"false") << "\n}\n";
    return out&&passed&&isolated?0:10;
}
