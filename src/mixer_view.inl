// Main mixer view. Coordinates share the same logical grid as pointer hit testing.
#ifdef EQ_BY_APP
constexpr float MixerHeight=866.f;
#else
constexpr float MixerHeight=900.f;
#endif
void fill(D2D1_RECT_F r,D2D1_COLOR_F c){brush->SetColor(c);target->FillRectangle(r,brush.Get());}
void border(D2D1_RECT_F r,D2D1_COLOR_F c,float width=1){brush->SetColor(c);target->DrawRectangle(r,brush.Get(),width);}
void rounded(D2D1_RECT_F r,D2D1_COLOR_F c,float radius=5){brush->SetColor(c);target->FillRoundedRectangle(D2D1::RoundedRect(r,radius,radius),brush.Get());}
void rule(float x,float y,float right){fill({x,y,right,y+1},line);}
void text(const std::wstring& s,D2D1_RECT_F r,D2D1_COLOR_F c=ink,IDWriteTextFormat* fmt=nullptr){brush->SetColor(c);target->DrawTextW(s.c_str(),UINT32(s.size()),fmt?fmt:normal.Get(),r,brush.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);}
void centered(const std::wstring& s,D2D1_RECT_F r,D2D1_COLOR_F c=ink){fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);fontSmall->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);text(s,r,c,fontSmall.Get());fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);fontSmall->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);}
void button(float x,float y,float w,float h,const std::wstring& label,int action,int index=0,int value=0,bool active=false){
 D2D1_RECT_F r{x,y,x+w,y+h};auto accent=(action==26)?coral:mint;
 rounded(r,active?D2D1::ColorF(.17f,.29f,.28f):panel,4);
 brush->SetColor(active?accent:line);target->DrawRoundedRectangle(D2D1::RoundedRect(r,4,4),brush.Get(),active?1.2f:.6f);
 bool dropdown=action==1||(action==12&&index!=7)||action==13||action==27||action==28||action==33||action==37||action==AppMonitorOptionsAction;
#ifndef EQ_BY_APP
 dropdown|=action==5;
#endif
 if(dropdown){text(label,{x+9,y+6,x+w-22,y+h-2},active?accent:ink,fontSmall.Get());brush->SetColor(muted);target->DrawLine({x+w-15,y+h/2-2},{x+w-11,y+h/2+2},brush.Get());target->DrawLine({x+w-11,y+h/2+2},{x+w-7,y+h/2-2},brush.Get());}
 else centered(label,{x+3,y,x+w-3,y+h},active?accent:ink);
 hits.push_back({r,action,index,value});
}
#include "spectrum_view.inl"
void meter(float x,float y,float w,float h,float peak){
 rounded({x,y,x+w,y+h},dark,3);int level=int(std::clamp((20.f*log10f(std::max(peak,1e-6f))+60)/60,0.f,1.f)*36);
 for(int i=0;i<36;i++){auto c=i>32?coral:(i>27?D2D1::ColorF(.87f,.75f,.40f):mint);if(i>=level)c=D2D1::ColorF(.12f,.20f,.23f);fill({x+3,y+h-(i+1)*h/36+1,x+w-3,y+h-i*h/36-1},c);}
}
void fader(float x,float y,float w,float h,int index,bool physical){
 auto& s=strip(index);auto c=channelColor(index,physical);float mid=x+w/2;float pos=y+(12-s.db)/72*h;
#ifdef EQ_BY_APP
 const float level=std::clamp(s.db/12.f,0.f,1.f);
 const auto yellow=D2D1::ColorF(.96f,.79f,.31f);
 const auto red=D2D1::ColorF(.98f,.30f,.29f);
 const auto low=level<.5f?mint:yellow;
 const auto high=level<.5f?yellow:red;
 const float blend=level<.5f?level*2.f:level*2.f-1.f;
 c=D2D1::ColorF(low.r+(high.r-low.r)*blend,low.g+(high.g-low.g)*blend,
                 low.b+(high.b-low.b)*blend);
#endif
 rounded({mid-3,y,mid+3,y+h},dark,3);rounded({mid-2,pos,mid+2,y+h},c,2);
 for(int tick=0;tick<=6;tick++){float ty=y+tick*h/6;brush->SetColor(line);target->DrawLine({x-9,ty},{x-3,ty},brush.Get());if(index<Sources)text(std::to_wstring(12-tick*12),{x-37,ty-8,x-13,ty+11},muted,fontSmall.Get());}
 rounded({mid-17,pos-10,mid+17,pos+10},c,4);fill({mid-10,pos-1,mid+10,pos+1},dark);
 centered(num(s.db)+L" dB",{mid-33,y+h+12,mid+33,y+h+34});
 hits.push_back({{x-12,y,x+w+12,y+h},20,index,0});
}
void knob(float x,float y,const std::wstring& label,float value,int index,int band){
 centered(label,{x-28,y-48,x+28,y-26},muted);brush->SetColor(line);target->DrawEllipse(D2D1::Ellipse({x,y},22,22),brush.Get(),2);
 float angle=-2.3f+(value+12)/24*4.6f;brush->SetColor(mint);target->DrawLine({x+sinf(angle)*16,y-cosf(angle)*16},{x+sinf(angle)*23,y-cosf(angle)*23},brush.Get(),3);
 centered(num(value),{x-22,y-14,x+22,y+14});hits.push_back({{x-25,y-25,x+25,y+25},21,index,band});
}
std::wstring sourceEndpointLabel(int i){
 if(i==PlayerSource)return L"WAV estéreo · 48 kHz";
#ifdef EQ_BY_APP
 if(i>=3)return appLabels[i-3].empty()?L"Escolher aplicativo":appLabels[i-3];
#endif
 auto label=endpointName(connections.input[i]);
 if(i>=3)return sourceRender(i)?L"EQ Virtual Audio":(connections.input[i].empty()?L"Selecionar entrada":L"Driver EQ indisponível");
 const std::wstring prefix=L"Microfone (";if(label.find(prefix)==0&&label.back()==L')')return label.substr(prefix.size(),label.size()-prefix.size()-1);
 return connections.input[i].empty()?L"Selecionar entrada":label;
}
void draw(RECT paintDirty){
 if(!target){RECT rc;GetClientRect(window,&rc);factory->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),D2D1::HwndRenderTargetProperties(window,D2D1::SizeU(rc.right,rc.bottom)),&target);if(!target)return;target->CreateSolidColorBrush(ink,&brush);}
 RECT rc;GetClientRect(window,&rc);sx=rc.right/1670.f;sy=rc.bottom/MixerHeight;target->BeginDraw();target->SetTransform(D2D1::Matrix3x2F::Scale(sx,sy));target->PushAxisAlignedClip({paintDirty.left/sx,paintDirty.top/sy,paintDirty.right/sx,paintDirty.bottom/sy},D2D1_ANTIALIAS_MODE_ALIASED);target->Clear(base);hits.clear();
 fill({0,0,1670,66},dark);rounded({18,19,22,46},coral,2);text(L"EQ",{33,20,77,49},ink,title.Get());
#ifdef EQ_BY_APP
 text(L"POR APP",{84,25,159,48},mint,fontSmall.Get());
#else
 text(L"MIXER",{84,25,159,48},muted,fontSmall.Get());
#endif
 button(176,17,212,34,scene,1);button(400,17,82,34,L"Salvar",2);button(502,17,160,34,L"+ Entrada",3,0,0,true);text(std::to_wstring(microphones)+L" / 3",{676,25,756,48},muted,fontSmall.Get());
 button(1216,17,126,34,engineRequested?L"Parar áudio":L"Iniciar áudio",4,0,0,audio.running());button(1354,17,140,34,L"Dispositivos",5);button(1506,17,140,34,L"Menu",33);
 std::vector<int> visible;for(int i=0;i<microphones;i++)visible.push_back(i);
#ifdef EQ_BY_APP
 visible.push_back(SystemSource);
#endif
 for(int i=3;i<=PlayerSource;i++)visible.push_back(i);int count=int(visible.size());scroll=std::clamp(scroll,0,std::max(0,count-6));
 for(int col=0;col<6&&col+scroll<count;col++){
  int i=visible[col+scroll];float x=col*208.f;auto& s=settings.source[i];auto accent=channelColor(i,i<3);rounded({x+8,80,x+204,824},card,6);
  rounded({x+16,93,x+19,109},accent,1);text(names[i],{x+26,89,x+157,117},ink,title.Get());button(x+160,88,32,26,s.enabled?L"ON":L"OFF",11,i,0,s.enabled);
  if(i==SystemSource)text(L"Captura automática",{x+16,130,x+192,162},ink,fontSmall.Get());
  else button(x+16,130,176,32,sourceEndpointLabel(i),12,i);
  text(L"Preset",{x+16,177,x+61,198},muted,fontSmall.Get());button(x+65,171,127,30,(presets[i]==5&&!customPresetNames[i].empty()?customPresetNames[i]:presetName[std::clamp(presets[i],0,5)]),13,i);
  bool selected=i==PlayerSource||i==SystemSource||(i<3?!connections.input[i].empty():sourceRender(i)!=nullptr);bool connected=i==PlayerSource||((metrics.inputsMask&(1u<<i))!=0);auto status=selected?(audio.running()?(connected?L"Conectado":L"Entrada indisponível"):L"Pronto"):L"Sem dispositivo";
#ifdef EQ_BY_APP
  if(i>=3&&i<7){selected=!connections.input[i].empty();status=appBindings[i-3].status.c_str();}
  if(i==SystemSource){
   status=!s.enabled?L"Desativado":!audio.running()?L"Pronto":connected?L"Captura ativa":L"Aguardando áudio";
   selected=s.enabled;connected=connected||s.enabled;
  }
#endif
  rounded({x+17,216,x+22,221},selected?(audio.running()&&!connected?coral:mint):muted,2);text(status,{x+30,209,x+192,233},muted,fontSmall.Get());
  rule(x+16,238,x+192);text(i<3?L"EQ DE VOZ":L"EQUALIZADOR",{x+16,251,x+135,274},muted,fontSmall.Get());button(x+137,246,55,26,L"Editar",14,i);
  if(i<3){
   rounded({x+16,287,x+192,382},dark,4);brush->SetColor(line);for(int grid=1;grid<4;grid++){float gy=292+grid*21.f;target->DrawLine({x+23,gy},{x+185,gy},brush.Get(),.5f);float gx=x+23+grid*40.f;target->DrawLine({gx,294},{gx,361},brush.Get(),.5f);}
   D2D1_POINT_2F previous{};for(int px=0;px<161;px++){float gy=328-std::clamp(micResponse[i][px],-12.f,12.f)*2.7f;D2D1_POINT_2F point{x+24+px,gy};if(px){brush->SetColor(mint);target->DrawLine(previous,point,brush.Get(),1.5f);}previous=point;}
   text(L"20 Hz",{x+23,362,x+86,382},muted,fontSmall.Get());text(L"20 kHz",{x+139,362,x+189,382},muted,fontSmall.Get());
  }else {knob(x+48,332,L"Grave",s.eq[2],i,2);knob(x+104,332,L"Médio",s.eq[5],i,5);knob(x+160,332,L"Agudo",s.eq[8],i,8);}
  rule(x+16,398,x+192);
  if(i<3){button(x+16,413,83,30,s.compressor>1?L"Comp "+num(s.compressor):L"Comp OFF",15,i,0,s.compressor>1);button(x+109,413,83,30,L"Gate "+num(s.gate,0),16,i);button(x+16,455,110,28,s.monitor?L"Monitor ON":L"Monitor OFF",17,i,0,s.monitor);button(x+136,455,56,28,L"− Mic",18,i);}
  else {text(L"Pan",{x+16,419,x+58,441},muted,fontSmall.Get());button(x+62,413,84,30,s.pan==0?L"Centro":((s.pan<0?L"E ":L"D ")+num(fabs(s.pan)*100,0)+L"%"),19,i);text(L"E / D",{x+153,419,x+194,441},muted,fontSmall.Get());button(x+16,455,176,28,s.bypass?L"Efeitos em bypass":L"Efeitos ligados",22,i,0,!s.bypass);}
  if(i<3&&s.compressor>1){
   const auto reduction=metrics.compressorReduction[i];
   const auto label=s.bypass?L"Compressor em bypass":s.mic[MicMix]<=0?L"Mix de efeitos em 0%":
     L"Comp "+num(-reduction)+L" dB · limiar "+num(s.mic[CompThreshold],0);
   text(label,{x+17,487,x+195,511},reduction>.1f?mint:muted,fontSmall.Get());
  }
  meter(x+20,514,18,258,metrics.peak[i]);fader(x+85,514,14,258,i,i<3);
  for(int b=0;b<Buses;b++){
#ifdef EQ_BY_APP
   if(b==0&&i<3){
    const auto& monitor=settings.appMonitor;
    const bool listening=monitor.a1Mic==i&&validAppMonitor(monitor);
    const bool direct=s.send[0];
    std::wstring label=direct?L"A1 direto":L"A1";
    if(listening)label=std::wstring(direct?L"A1 + ":L"A1 · ")+busName[monitor.source];
    button(x+128,514,64,28,label,ListenMicOnA1Action,i,0,listening||direct);
    continue;
   }
#endif
   const bool returned=isReturnRoute(i,b)||isDirectAppRoute(i,b);
   button(x+128,514+b*36.f,64,28,returned?std::wstring(busName[b])+L" ×":busName[b],23,i,b,s.send[b]&&!returned);
  }
  button(x+128,704,64,24,L"Mono",24,i,0,s.mono);button(x+128,736,64,24,L"Solo",25,i,0,s.solo);button(x+128,768,64,24,L"Mute",26,i,0,s.mute);
 }
 const float rx=1258;
 std::wstring elapsed=L"Parado";
 if(recording){
  const auto seconds=std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now()-recordStart).count();
  elapsed=std::to_wstring(seconds/60)+L":"+(seconds%60<10?L"0":L"")+std::to_wstring(seconds%60);
 }
#ifdef EQ_BY_APP
 rounded({rx+8,80,1662,142},card,6);
 text(L"SAÍDAS A1–A3",{rx+24,86,1650,111},muted,title.Get());
 for(int b=0;b<3;b++){
  const float x=rx+24+b*124.f;
  const bool failed=audio.running()&&metrics.blocks>0&&!connections.output[b].empty()&&!(metrics.outputsMask&(1u<<b));
  const auto* capture=busCapture(b);
  const auto destination=capture?capture->name.substr(0,capture->name.find(L" (")):
    connections.output[b].empty()?L"Escolher":shortEndpoint(connections.output[b]);
  button(x,111,118,24,std::wstring(busName[b])+(failed?L" ! ":L" · ")+destination,27,b);
 }
 rounded({rx+8,147,1662,209},card,6);
 text(L"SAÍDAS VIRTUAIS",{rx+24,153,rx+207,177},muted,title.Get());
 button(rx+209,151,157,24,L"Mixer do Windows",36);
 for(int b=3;b<Buses;b++){
  const float x=rx+24+(b-3)*186.f;
  const auto& id=connections.output[b];
  const bool active=(metrics.outputsMask&(1u<<b))!=0;
  const bool assigned=!id.empty()&&id!=internalBus;
  const bool failed=assigned&&audio.running()&&metrics.blocks>0&&!active;
  const auto* cable=busCapture(b);
  const auto label=id==internalBus?L"Gravador interno":
    cable?cable->name:assigned?shortEndpoint(id):L"Escolher saída";
  button(x,177,180,25,std::wstring(busName[b])+(failed?L" ! ":L" · ")+label,27,b,0,active);
 }
 rounded({rx+8,214,1662,268},card,6);
 text(L"GRAVADOR / PLAYER",{rx+24,218,rx+244,240},muted,title.Get());
 text(elapsed,{rx+283,220,1645,241},recording?coral:muted,fontSmall.Get());
 button(rx+24,240,48,22,busName[settings.recordBus],28);
 button(rx+77,240,62,22,recording?L"Gravando":L"Gravar",29,0,0,recording);
 button(rx+144,240,54,22,L"Parar",30);
 button(rx+203,240,80,22,L"Abrir WAV",9);
 button(rx+288,240,80,22,L"Parar WAV",31);
 drawSpectrum(rx);
#else
 rounded({rx+8,80,1662,180},card,6);text(L"SAÍDAS A1–A3",{rx+24,91,1650,118},muted,title.Get());
 for(int b=0;b<3;b++){float x=rx+24+b*128.f;text(busName[b],{x,118,x+114,138},muted,fontSmall.Get());button(x,140,116,29,busCapture(b)?L"Cabo EQ":shortEndpoint(connections.output[b]),27,b);}
 rounded({rx+8,188,1662,286},card,6);
 text(L"SAÍDAS VIRTUAIS",{rx+24,198,rx+237,225},muted,title.Get());
 button(rx+238,198,128,25,L"Como usar",34);
 for(int b=3;b<Buses;b++){
  float x=rx+24+(b-3)*196.f;
  text(std::wstring(busName[b])+L" · Entrada no app",{x,227,x+170,247},muted,fontSmall.Get());
  button(x,249,170,27,virtualOutputLabel(b),27,b,0,busCapture(b)!=nullptr);
 }
 rounded({rx+8,294,1662,402},card,6);text(L"GRAVADOR",{rx+24,304,rx+228,327},muted,title.Get());
 text(elapsed,{rx+279,304,1650,327},recording?coral:muted,fontSmall.Get());
 button(rx+24,329,82,28,busName[settings.recordBus],28);button(rx+118,329,118,28,recording?L"Gravando":L"Gravar",29,0,0,recording);button(rx+248,329,118,28,L"Parar",30);button(rx+24,366,168,26,L"Abrir WAV",9);button(rx+204,366,162,26,L"Parar player",31);
#endif
 rounded({rx+8,410,1662,824},card,6);
 text(L"MASTERS",{rx+24,420,rx+122,444},muted,title.Get());
 const auto& monitor=settings.appMonitor;
 for(int b=FirstAppBus;b<Buses;b++){
  const auto label=std::wstring(monitor.source==b?L"Parar ":L"Ouvir ")+busName[b];
  button(rx+124+(b-FirstAppBus)*69.f,417,65,25,label,ListenAppBusAction,b,0,monitor.source==b);
 }
 button(rx+263,417,105,25,std::wstring(busName[monitor.outputBus()])+L" · "+num(monitor.db,0)+L" dB",AppMonitorOptionsAction);
 for(int b=0;b<Buses;b++){
  float x=rx+16+b*76.f;int i=Sources+b;auto& s=settings.bus[b];
  centered(busName[b],{x+8,445,x+68,469});button(x+8,472,60,24,L"EQ",14,i);button(x+8,502,60,24,L"Mono",24,i,0,s.mono);button(x+8,532,60,24,L"Mute",26,i,0,s.mute);
  meter(x+8,568,12,204,metrics.peak[i]);fader(x+43,568,10,204,i,b<3);centered(L"Lim "+num(metrics.reduction[i]*100,0)+L"%",{x,806,x+76,824},muted);
 }
 const auto page=std::to_wstring(scroll+1)+L"–"+std::to_wstring(std::min(count,scroll+6))+L" de "+std::to_wstring(count);
 std::wstring battery;
 {
  std::lock_guard<std::mutex> lock(telemetryMutex);
  const bool stale=telemetryTick&&GetTickCount64()-telemetryTick>65000;
  battery=stale?L"Leitura desatualizada":(telemetry.battery>=0?std::to_wstring(telemetry.battery)+L"% · "+(telemetry.charging?L"Carregando":L"Não carregando"):telemetry.status);
 }
 fill({0,832,1670,MixerHeight},dark);
#ifdef EQ_BY_APP
 button(12,837,25,24,L"‹",32,0,-1);button(43,837,25,24,L"›",32,0,1);
 for(float x:{150.f,630.f,947.f,1091.f})fill({x,841,x+1,857},line);
 text(page,{81,841,143,861},muted,fontSmall.Get());
 text(audio.status(),{164,841,617,861},audio.running()?mint:muted,fontSmall.Get());
 text(L"MCHOSE · "+battery,{645,841,933,861},muted,fontSmall.Get());
 int sources=0;for(int i=3;i<7;i++)sources+=!connections.input[i].empty();
 text(L"Aplicativos "+std::to_wstring(sources)+L"/4",{961,841,1078,861},muted,fontSmall.Get());
 const auto& footerNotice=!cablePlaybackWarning.empty()?cablePlaybackWarning:notice.empty()?recoveryStatus:notice;
 text(footerNotice,{1106,841,1654,861},cablePlaybackWarning.empty()?muted:coral,fontSmall.Get());
#else
 button(12,840,28,26,L"‹",32,0,-1);button(48,840,28,26,L"›",32,0,1);
 text(page,{92,845,222,868},muted,fontSmall.Get());text(audio.status(),{240,845,1654,868},audio.running()?mint:muted,fontSmall.Get());
 text(L"MCHOSE · "+battery,{16,876,563,898},muted,fontSmall.Get());
 int sources=0,buses=0;for(int i=3;i<7;i++)sources+=sourceRender(i)!=nullptr;for(int b=3;b<5;b++)buses+=busCapture(b)!=nullptr;
 text(L"Fontes "+std::to_wstring(sources)+L"/4 · Cabos B "+std::to_wstring(buses)+L"/2",{580,876,828,898},muted,fontSmall.Get());
 text(notice,{846,876,1654,898},muted,fontSmall.Get());
#endif
 target->PopAxisAlignedClip();if(target->EndDraw()==D2DERR_RECREATE_TARGET){
 target.Reset();brush.Reset();}
}
