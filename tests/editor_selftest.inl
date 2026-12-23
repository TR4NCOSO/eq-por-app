// Exercise the real Win32 controls without opening audio or loading user scenes.
int editorSelfTest(){
 std::ofstream report("validation/editor-selftest.txt");int failures=0;
 auto expect=[&](bool ok,const char* message){if(!ok){report<<"FAIL "<<message<<'\n';failures++;}};
 auto closeEditor=[&]{if(editor&&IsWindow(editor))DestroyWindow(editor);editor=nullptr;};
 auto openHidden=[&](int index){closeEditor();editIndex=index;editor=CreateWindowExW(0,L"EQEditor",L"Editor self-test",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,0,0,996,759,nullptr,nullptr,instance,nullptr);expect(editor!=nullptr,"hidden editor creation");return editor!=nullptr;};
 auto control=[&](int id){HWND value=GetDlgItem(editor,id);expect(value!=nullptr,"required native control exists");return value;};
 auto set=[&](int id,const wchar_t* value){HWND field=control(id);if(field)SetWindowTextW(field,value);};
 auto click=[&](int id){HWND field=control(id);if(field)SendMessageW(editor,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),LPARAM(field));};
 auto tick=[&](int id,bool value){HWND field=control(id);if(field){SendMessageW(field,BM_SETCHECK,value?BST_CHECKED:BST_UNCHECKED,0);SendMessageW(editor,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),LPARAM(field));}};
 auto combo=[&](int id,int value){HWND field=control(id);if(field){SendMessageW(field,CB_SETCURSEL,value,0);SendMessageW(editor,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),LPARAM(field));}};
 auto closeFloat=[](float a,float b){return std::isfinite(a)&&fabs(a-b)<.001f;};
 settings=Settings{};names[3]=L"Fonte QA";names[0]=L"Mic QA";microphones=1;
 auto& initial=settings.source[3];initial.eq[5]=-4;initial.db=-5.5f;initial.pan=.3f;initial.preamp=-2.5f;initial.compressor=8.5f;initial.gate=-66;initial.ceiling=-6;initial.monitor=true;initial.mute=true;initial.solo=true;initial.mono=true;initial.send[0]=true;initial.sendDb[1]=-3.5f;const float initialBand4=initial.eq[4];settings.source[4].eq[5]=3;presets[3]=2;customPresetNames[3]=L"Anterior QA";
 if(openHidden(3)){
  set(2200,L"-2,7");expect(closeFloat(settings.source[3].preamp,-2.7f),"valid preamp EN_CHANGE publishes immediately");
  HWND preamp=control(2800);if(preamp){expect(int(SendMessageW(preamp,TBM_GETPOS,0,0))==-27,"preamp field synchronizes its slider");SendMessageW(preamp,TBM_SETPOS,TRUE,-32);SendMessageW(editor,WM_HSCROLL,MAKEWPARAM(SB_THUMBPOSITION,-32),LPARAM(preamp));}
  expect(closeFloat(settings.source[3].preamp,-3.2f),"preamp slider publishes immediately");
  set(1005,L"6,0");expect(closeFloat(settings.source[3].eq[5],6),"band EN_CHANGE publishes before any button");
  HWND slider=control(1105);if(slider){int position=int(SendMessageW(slider,TBM_GETPOS,0,0));SendMessageW(slider,TBM_SETPOS,TRUE,position+10);SendMessageW(editor,WM_VSCROLL,MAKEWPARAM(SB_THUMBPOSITION,position+10),LPARAM(slider));}
  expect(closeFloat(settings.source[3].eq[5],5),"band slider publishes its gain immediately");
  set(1004,L"-");expect(closeFloat(settings.source[3].eq[4],initialBand4),"incomplete field keeps its last valid setting");
  set(1005,L"2,5");expect(closeFloat(settings.source[3].eq[5],2.5f)&&closeFloat(settings.source[3].eq[4],initialBand4),"valid band publishes while another band is incomplete");
  tick(2000,false);expect(!settings.source[3].graphic,"graphic EQ toggle publishes immediately");tick(2000,true);
  tick(2001,true);expect(settings.source[3].parametric,"parametric toggle publishes immediately");
  tick(2002,false);expect(!settings.source[3].enabled,"channel enable toggle publishes immediately");tick(2002,true);
  tick(2003,true);expect(settings.source[3].bypass,"bypass toggle publishes immediately");tick(2003,false);
  set(2400,L"Fonte editada QA");combo(2401,2);expect(names[3]==L"Fonte editada QA"&&channelColors[3]==2,"source name and color publish immediately");
  set(1005,L"nan");expect(closeFloat(settings.source[3].eq[5],2.5f),"NaN keeps the last valid live value");
  click(1);expect(editor&&IsWindow(editor),"Concluir rejects invalid active-page input and stays open");
  set(1005,L"13");expect(closeFloat(settings.source[3].eq[5],2.5f),"out-of-range input keeps the last valid value");
  set(1005,L"1,5");expect(closeFloat(settings.source[3].eq[5],1.5f),"correcting invalid input publishes immediately");
  set(1004,L"-");click(2101);expect(editor&&IsWindow(editor),"tab switch validates the current page");
  set(1004,L"0");click(2101);
  tick(1200,true);set(1300,L"90,0");set(1400,L"0");set(1500,L"0,707");combo(1600,2);
  expect(settings.source[3].peq[0].enabled&&closeFloat(settings.source[3].peq[0].hz,90)&&closeFloat(settings.source[3].peq[0].db,0)&&closeFloat(settings.source[3].peq[0].q,.707f)&&settings.source[3].peq[0].type==2,"PEQ checkbox, values and filter combo publish immediately");
  click(2102);set(2201,L"-25");set(2300,L"-12,5");
  expect(closeFloat(settings.source[3].pan,-.25f)&&closeFloat(settings.source[3].sendDb[0],-12.5f),"source pan and send publish immediately on mix page");
  if(HWND knob=control(2201+EqSliderOffset)){
   expect(SendMessageW(knob,TBM_GETPOS,0,0)==375,"typed pan updates the rotary position");
   SendMessageW(knob,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),0);
   expect(closeFloat(settings.source[3].pan,-.2f),"rotary wheel publishes the pan");
  }
  if(HWND sendSlider=control(2300+EqSliderOffset)){
   SendMessageW(sendSlider,TBM_SETPOS,TRUE,500);
   SendMessageW(editor,WM_HSCROLL,TB_THUMBTRACK,LPARAM(sendSlider));
   expect(closeFloat(settings.source[3].sendDb[0],-24.f),"send slider publishes the gain");
  }
  expect(closeFloat(settings.source[3].compressor,8.5f)&&closeFloat(settings.source[3].gate,-66)&&closeFloat(settings.source[3].ceiling,-6),"sound source dynamics remain unchanged when inapplicable");
  click(2100);set(2200,L"-4");set(1000,L"5");click(2700);
  expect(closeFloat(settings.source[3].eq[0],0)&&closeFloat(settings.source[3].eq[5],0),"reset immediately zeros graphic bands");
  expect(closeFloat(settings.source[3].preamp,-4),"band reset leaves preamp unchanged");
  settings.source[3].db=-7.75f;settings.source[3].send[4]=true;set(1001,L"-1");
  click(1);expect(!editor||!IsWindow(editor),"Concluir closes after active page becomes valid");
  const auto& applied=settings.source[3];expect(closeFloat(applied.preamp,-4)&&closeFloat(applied.eq[5],0)&&applied.parametric&&applied.peq[0].enabled&&applied.peq[0].type==2,"Concluir retains live EQ and filter changes");
  expect(closeFloat(applied.db,-7.75f)&&applied.mute&&applied.solo&&applied.mono&&applied.monitor&&applied.send[0]&&applied.send[4],"live editor preserves fader, routing and channel controls");
  expect(closeFloat(applied.compressor,8.5f)&&closeFloat(applied.gate,-66)&&closeFloat(applied.ceiling,-6)&&closeFloat(applied.sendDb[1],-3.5f),"live edits preserve source dynamics and unrelated sends");
  expect(closeFloat(settings.source[4].eq[5],3),"editing one source preserves other sources");
 }
 // Fechar and Escape keep values already published by EN_CHANGE.
 if(openHidden(3)){set(1005,L"-2,25");SendMessageW(editor,WM_KEYDOWN,VK_ESCAPE,0);expect(closeFloat(settings.source[3].eq[5],-2.25f),"Escape retains live changes");expect(!editor||!IsWindow(editor),"Escape closes the editor");}
 if(openHidden(3)){set(1005,L"3,25");click(2);expect(!editor||!IsWindow(editor),"Fechar closes the editor");expect(closeFloat(settings.source[3].eq[5],3.25f),"Fechar retains live changes");}
 // Hardware-free DSP check: an actual preamp EN_CHANGE applies -6 dB to a known tone.
 {
  const auto savedSettings=settings;settings=Settings{};settings.source[3].send[0]=true;settings.bus[0].ceiling=0;
  if(openHidden(3)){
   Dsp dsp;std::array<std::array<Stereo,Block>,Sources> input{};std::array<std::array<Stereo,Block>,Buses> output{};
   for(int frame=0;frame<Block;frame++){float sample=.05f*std::sin(float(2*3.141592653589793*1000*frame/Rate));input[3][frame]={sample,sample};}
   auto measure=[&](int warmBlocks){for(int n=0;n<warmBlocks;n++)dsp.process(input,output,Block,settings);double sum=0;int count=0;for(int n=0;n<24;n++){dsp.process(input,output,Block,settings);for(auto sample:output[0]){sum+=double(sample.l)*sample.l;count++;}}return std::sqrt(sum/count);};
   double before=measure(240);set(2200,L"-6");double after=measure(8);double ratio=after/std::max(before,1e-12);report<<"live-preamp-rms-ratio "<<ratio<<" expected 0.501187\n";
   expect(closeFloat(settings.source[3].preamp,-6),"offline DSP edit updated preamp setting");expect(std::isfinite(ratio)&&fabs(ratio-.501187)<.015,"offline DSP RMS follows live -6 dB preamp without Concluir");
   set(2200,L"14,8");set(1005,L"6");
   const auto curve=eqBuildCurve(settings.source[3],nullptr);
   const int band=eqFrequencyOffset(1000);
   expect(fabs(curve.center-14.8)<.01&&fabs(curve.gains[band]-20.8)<.03,"graph includes preamp plus EQ above 12 dB");
   expect(curve.y(band)>EqGraphTop&&curve.y(band)<curve.y(0)-10,"high preamp still shows the band boost inside the graph");
   set(1005,L"-6");
   const auto cut=eqBuildCurve(settings.source[3],nullptr);
   expect(fabs(cut.gains[band]-8.8)<.03&&cut.y(band)>cut.y(0)+10,"high preamp still shows the band cut inside the graph");
   set(1005,L"6");
   Strip bus;bus.preamp=24;bus.eq[5]=12;
   const auto combined=eqBuildCurve(settings.source[3],&bus);
   expect(fabs(combined.center-38.8)<.01&&combined.halfRange>12&&combined.y(band)>EqGraphTop,"graph expands for summed source and bus boost");
   closeEditor();
  }
  settings=savedSettings;
 }
 {
  Settings effective;
  Metrics meters;
  meters.reduction[Sources]=.3f;
  meters.reduction[Sources+1]=.8f;
  meters.reduction[Sources+FirstAppBus]=.5f;
  effective.source[3].send[0]=effective.source[3].send[FirstAppBus]=true;
  expect(eqLimiterIndex(effective,meters,3,-1)==Sources+FirstAppBus,"source reports the strongest limiter on its sends");
  expect(eqLimiterIndex(effective,meters,3,0)==Sources,"source reports the selected bus limiter");
  effective.bus[FirstAppBus].mute=true;
  expect(eqLimiterIndex(effective,meters,3,-1)==Sources,"muted buses are skipped in source limiter feedback");
  effective.source[3].mute=true;
  expect(eqLimiterIndex(effective,meters,3,-1)==3,"a muted source does not report bus reduction");
 }
 settings.bus[0].pan=.4f;settings.bus[0].compressor=7;settings.bus[0].gate=-55;settings.bus[0].sendDb[0]=-7;
 if(openHidden(Sources)){
  set(1005,L"4");expect(closeFloat(settings.bus[0].eq[5],4),"bus graphic EQ publishes immediately");click(2102);set(2200,L"-2,25");
  expect(closeFloat(settings.bus[0].preamp,-2.25f),"bus preamp publishes immediately");
  expect(GetDlgItem(editor,2201)==nullptr&&GetDlgItem(editor,2202)==nullptr&&GetDlgItem(editor,2300)==nullptr,"bus page omits inapplicable source controls");
  expect(closeFloat(settings.bus[0].pan,.4f)&&closeFloat(settings.bus[0].compressor,7)&&closeFloat(settings.bus[0].gate,-55)&&closeFloat(settings.bus[0].sendDb[0],-7),"bus editing preserves inapplicable source settings");closeEditor();
 }
 settings.source[0].db=4;settings.source[0].monitor=true;settings.source[0].send[3]=true;
 if(openHidden(0)){click(2102);set(2201,L"-25");set(2202,L"3,5");set(2203,L"-40");set(2204,L"-3");
  expect(closeFloat(settings.source[0].pan,-.25f)&&closeFloat(settings.source[0].compressor,3.5f)&&closeFloat(settings.source[0].gate,-40)&&closeFloat(settings.source[0].ceiling,-3),"microphone fields publish immediately with correct units");
  expect(closeFloat(settings.source[0].db,4)&&settings.source[0].monitor&&settings.source[0].send[3],"microphone monitor, fader and routing remain independent");closeEditor();
 }
 if(openHidden(0)){
  auto savedOther=settings.source[3].mic;auto savedBus=settings.bus[0].mic;float originalFader=settings.source[0].db;click(2103);
  set(3000+NoiseReduction,L"12");set(3000+CompAttack,L"7,5");set(3000+Highpass,L"90");
  expect(closeFloat(settings.source[0].mic[NoiseReduction],12)&&closeFloat(settings.source[0].mic[CompAttack],7.5f)&&closeFloat(settings.source[0].mic[Highpass],90),"advanced microphone parameters update live");
  set(3000+NoiseReduction,L"nan");set(3000+DeessAmount,L"6");expect(closeFloat(settings.source[0].mic[NoiseReduction],12)&&closeFloat(settings.source[0].mic[DeessAmount],6),"invalid voice field does not block other valid effects");
  set(3000+NoiseReduction,L"12");combo(3100,1);expect(closeFloat(settings.source[0].mic[Highpass],75)&&closeFloat(settings.source[0].db,originalFader)&&settings.source[0].monitor&&settings.source[0].send[3],"voice preset preserves fader monitor and routes");
  expect(settings.source[3].mic==savedOther&&settings.bus[0].mic==savedBus,"voice editing preserves other source and bus parameters");click(2102);expect(closeFloat(settings.source[0].compressor,2.2f),"voice preset compressor survives tab switch");closeEditor();
 }
 if(openHidden(3)){expect(GetDlgItem(editor,2103)==nullptr,"sound sources omit microphone processing tab");closeEditor();}
 closeEditor();report<<(failures?"FAIL":"PASS")<<" editor live-update, validation, reset, close, sliders, decimal comma, filters, source/bus/microphone isolation\n";return failures?4:0;
}
