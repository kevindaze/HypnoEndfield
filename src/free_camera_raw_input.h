#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <atomic>
#include <array>
#include <mutex>
#include <BetterEndfield/HookChain.h>
#include "overlay_panel.h"
#include "free_camera_math.h"
namespace FreeCameraInput {
inline std::atomic_bool blocked{false},enabled{false},fpActive{false},orbitActive{false},hSceneActive{false},phoneModeActive{false},ready{false},focusLost{false},toggleHeld{false},escapeHeld{false},escapeRequested{false};
inline std::atomic_bool noNumpadMode{false},inBuildingMode{false},textInputFocused{false};
inline std::atomic<int> alpha0KeyCode{48},alpha9KeyCode{57};
inline std::atomic<int> hotkey{VK_F9},toggleRequests{0},panelToggleRequests{0},lastPanelToggleVk{0},mouseX{0},mouseY{0};
inline std::atomic<int> orbitDx{0},orbitDy{0},orbitWheel{0},orbitMidDblClicks{0};
inline std::atomic<ULONGLONG> lastMidDownAt{0};
inline bool NoNumpadActive(){return noNumpadMode.load()&&!inBuildingMode.load()&&!textInputFocused.load();}
inline bool IsTopRowDigitVk(int vk){return vk>='0'&&vk<='9';}
inline std::array<std::atomic_bool,256> keys{},rawKeys{};
inline std::array<std::atomic<ULONGLONG>,256> rawAt{};
inline std::atomic<ULONGLONG> keyboardPackets{0},mousePackets{0},lastMouse{0},filteredPackets{0},blockedSince{0};
inline HANDLE worker=nullptr,started=nullptr;inline DWORD workerId=0;
inline const BE_HookChainApiV1* api=nullptr;inline uint64_t dataHook=0,bufferHook=0;
using DataFn=UINT(WINAPI*)(HRAWINPUT,UINT,LPVOID,PUINT,UINT);
using BufferFn=UINT(WINAPI*)(PRAWINPUT,PUINT,UINT);
inline DataFn nextData=nullptr;inline BufferFn nextBuffer=nullptr;
inline bool Focused(){DWORD pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&pid);return pid==GetCurrentProcessId();}
inline bool OwnInput(){return Focused()&&!InteractionPanel::Editing();}
inline void ClearMotion(){mouseX=mouseY=0;orbitDx=orbitDy=orbitWheel=0;}
inline std::mutex shortcutMutex;
inline bool shortcutDown=false;
inline int shortcutKey=0;
inline ULONGLONG shortcutRawAt=0,unpairedPollPress=0;
inline std::mutex panelToggleMutex;
inline bool panelKeyDown[4]{false,false,false,false};
inline ULONGLONG panelKeyRawAt[4]{},panelKeyPollAt[4]{};
inline constexpr ULONGLONG ShortcutDeliveryWindow=45;

inline int PanelToggleSlot(int vk){
 if(vk==VK_F1)return 0;
 if(vk==VK_NUMPAD0)return 1;
 if(vk==VK_INSERT)return 2;
 if(vk=='0'&&NoNumpadActive())return 3;
 return -1;
}
inline std::atomic_bool rightClickToggleHeld{false};
inline std::atomic<ULONGLONG> rightClickRawAt{0};
inline void ObserveRightClickHypnoToggle(bool down,bool focused,ULONGLONG now,bool raw){
 // HypnoWorker 1.4 exact UX: Right-Click toggles Hypnosis Phone Mode (outside H-scene / FreeCam / HUD buttons)
 const bool allow=focused&&!enabled.load()&&!hSceneActive.load()&&!fpActive.load()&&!InteractionPanel::MouseOver();
 const ULONGLONG prevRaw=rightClickRawAt.load();
 if(!raw&&prevRaw&&now>=prevRaw&&now-prevRaw<ShortcutDeliveryWindow)return;
 if(raw)rightClickRawAt=now;
 const bool wasDown=rightClickToggleHeld.exchange(down);
 if(down&&!wasDown&&allow){
  lastPanelToggleVk=VK_RBUTTON;
  ++panelToggleRequests;
 }
}

inline void ObservePanelToggle(int vk,bool down,bool focused,ULONGLONG now,bool raw){
 const int slot=PanelToggleSlot(vk);
 if(slot<0)return;
 std::lock_guard lock(panelToggleMutex);
 const auto recent=[&](ULONGLONG at){return at&&(now<at||now-at<ShortcutDeliveryWindow);};
 if(!raw&&recent(panelKeyRawAt[slot]))return;
 bool duplicate=false;
 if(raw){
  panelKeyRawAt[slot]=now;
  duplicate=down&&recent(panelKeyPollAt[slot]);
  panelKeyPollAt[slot]=0;
 }
 if(down&&!panelKeyDown[slot]&&focused&&!duplicate){
  lastPanelToggleVk=vk;
  ++panelToggleRequests;
  if(!raw)panelKeyPollAt[slot]=now;
 }
 panelKeyDown[slot]=down;
}

inline void ObserveShortcut(int key,bool down,bool own,ULONGLONG now,bool raw){
 std::lock_guard lock(shortcutMutex);
 if(key!=hotkey.load())return;
 if(key!=shortcutKey){
  shortcutKey=key;shortcutDown=false;shortcutRawAt=unpairedPollPress=0;
 }
 const auto recent=[&](ULONGLONG at){return at&&(now<at||now-at<ShortcutDeliveryWindow);};
 if(!raw&&recent(shortcutRawAt))return;
 bool duplicate=false;
 if(raw){
  shortcutRawAt=now;
  duplicate=down&&recent(unpairedPollPress);
  unpairedPollPress=0;
 }
 toggleHeld=down&&own;
 if(down&&!shortcutDown&&own&&!duplicate){
  ++toggleRequests;
  if(!raw)unpairedPollPress=now;
 }
 shortcutDown=down;
}

inline void Clear(){
 for(auto& key:keys)key=false;
 for(auto& key:rawKeys)key=false;
 for(auto& at:rawAt)at=0;
 ClearMotion();escapeHeld=false;escapeRequested=false;
 std::lock_guard lock(shortcutMutex);
 shortcutKey=0;shortcutDown=false;shortcutRawAt=unpairedPollPress=0;toggleHeld=false;
}
inline bool IsCameraReleaseKey(int key){
 if(key==hotkey.load())return true;
 switch(key){
  case 'W':case 'A':case 'S':case 'D':case 'Q':case 'E':
  case VK_ESCAPE:case VK_SPACE:
  case VK_LBUTTON:case VK_RBUTTON:case VK_MBUTTON:case VK_XBUTTON1:case VK_XBUTTON2:
   return true;
  default:
   return (key>='1'&&key<='9')||(key>=VK_NUMPAD1&&key<=VK_NUMPAD9);
 }
}
// Wait only for camera/shortcut keys so latched JIS/IME/toggle virtual keys (e.g. VK_KANA, VK_OEM_AUTO) cannot trap input suppression after exit.
inline bool AllReleased(){for(int i=1;i<256;++i)if(IsCameraReleaseKey(i)&&keys[i])return false;return true;}
inline int NormalizeKey(int key,USHORT code,USHORT flags){if(key==VK_SHIFT)return code==0x36?VK_RSHIFT:VK_LSHIFT;if(key==VK_CONTROL)return flags&RI_KEY_E0?VK_RCONTROL:VK_LCONTROL;if(key==VK_MENU)return flags&RI_KEY_E0?VK_RMENU:VK_LMENU;return key;}
inline void RawButton(int key,bool down,ULONGLONG now){rawKeys[key]=down;keys[key]=down;rawAt[key]=now;}
// Observe before clearing the game's copy; do not change device registrations.
inline bool ProcessRaw(RAWINPUT& input,size_t available,bool own,bool suppress,ULONGLONG now){
 if(available<sizeof(RAWINPUTHEADER)||input.header.dwSize>available||input.header.dwSize<sizeof(RAWINPUTHEADER))return false;
 if(input.header.dwType==RIM_TYPEKEYBOARD){
  if(input.header.dwSize<offsetof(RAWINPUT,data)+sizeof(RAWKEYBOARD))return false;
  auto& key=input.data.keyboard;int vk=NormalizeKey(key.VKey,key.MakeCode,key.Flags);bool down=(key.Flags&RI_KEY_BREAK)==0;
  if(vk>0&&vk<255)RawButton(vk,down,now);
  ++keyboardPackets;
  const bool isShortcut=vk==hotkey.load();
  if(isShortcut)ObserveShortcut(vk,down,own,now,true);
  if(PanelToggleSlot(vk)>=0)ObservePanelToggle(vk,down,Focused(),now,true);
  const bool suppressTopDigit=NoNumpadActive()&&IsTopRowDigitVk(vk)&&(own||InteractionPanel::Editing());
  if(suppress||suppressTopDigit||(isShortcut&&own&&(toggleHeld||toggleRequests.load()>0))){key.Flags|=RI_KEY_BREAK;key.Message=key.Message==WM_SYSKEYDOWN||key.Message==WM_SYSKEYUP?WM_SYSKEYUP:WM_KEYUP;++filteredPackets;}
  return true;
 }
 if(input.header.dwType==RIM_TYPEMOUSE){
  if(input.header.dwSize<offsetof(RAWINPUT,data)+sizeof(RAWMOUSE))return false;
  auto& mouse=input.data.mouse;USHORT flags=mouse.usButtonFlags;
  for(auto item:{std::array<int,3>{VK_LBUTTON,RI_MOUSE_LEFT_BUTTON_DOWN,RI_MOUSE_LEFT_BUTTON_UP},{VK_RBUTTON,RI_MOUSE_RIGHT_BUTTON_DOWN,RI_MOUSE_RIGHT_BUTTON_UP},{VK_MBUTTON,RI_MOUSE_MIDDLE_BUTTON_DOWN,RI_MOUSE_MIDDLE_BUTTON_UP},{VK_XBUTTON1,RI_MOUSE_BUTTON_4_DOWN,RI_MOUSE_BUTTON_4_UP},{VK_XBUTTON2,RI_MOUSE_BUTTON_5_DOWN,RI_MOUSE_BUTTON_5_UP}}){if(flags&item[1])RawButton(item[0],true,now);if(flags&item[2])RawButton(item[0],false,now);}
  ++mousePackets;lastMouse=now;
  // Right-click enters/exits Hypnosis Phone Mode (matches HypnoWorker 1.4!)
  if(flags&RI_MOUSE_RIGHT_BUTTON_DOWN)ObserveRightClickHypnoToggle(true,Focused(),now,true);
  if(flags&RI_MOUSE_RIGHT_BUTTON_UP)ObserveRightClickHypnoToggle(false,Focused(),now,true);
  const bool inHScene=hSceneActive.load()||orbitActive.load()||fpActive.load();
  const bool hypnoCam=inHScene&&Focused()&&!InteractionPanel::MouseOver();
  if((flags&RI_MOUSE_MIDDLE_BUTTON_DOWN)&&hypnoCam){
   const auto prev=lastMidDownAt.exchange(now);
   if(prev&&now>=prev&&now-prev<=380){++orbitMidDblClicks;lastMidDownAt=0;}
  }
  const bool wheelEvt=(flags&RI_MOUSE_WHEEL)!=0;
  if(wheelEvt&&hypnoCam){orbitWheel+=int(static_cast<SHORT>(mouse.usButtonData));}
  if(((own&&enabled&&keys[VK_RBUTTON])||(hypnoCam&&fpActive&&(keys[VK_RBUTTON]||keys[VK_LBUTTON])))&&!(mouse.usFlags&MOUSE_MOVE_ABSOLUTE)){mouseX+=mouse.lLastX;mouseY+=mouse.lLastY;}
  if(orbitActive&&Focused()&&!InteractionPanel::MouseOver()&&(keys[VK_LBUTTON]||keys[VK_MBUTTON])&&!(mouse.usFlags&MOUSE_MOVE_ABSOLUTE)){orbitDx+=mouse.lLastX;orbitDy+=mouse.lLastY;}
  if(suppress){mouse.lLastX=mouse.lLastY=0;mouse.usButtonFlags=mouse.usButtonData=0;mouse.ulRawButtons=0;++filteredPackets;}
  else if(inHScene&&Focused()){
   // During H-scenes (EVEN when HUD is open!), ALWAYS block LMB/MMB/wheel (and RMB in FP)
   // so clicking/dragging to orbit NEVER triggers game attack!
   const bool blockR=fpActive&&(keys[VK_RBUTTON]||(flags&(RI_MOUSE_RIGHT_BUTTON_DOWN|RI_MOUSE_RIGHT_BUTTON_UP)));
   const bool blockL=keys[VK_LBUTTON]||(flags&(RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_LEFT_BUTTON_UP));
   const bool blockM=keys[VK_MBUTTON]||(flags&(RI_MOUSE_MIDDLE_BUTTON_DOWN|RI_MOUSE_MIDDLE_BUTTON_UP));
   if(blockL||blockM||blockR||wheelEvt){
    mouse.lLastX=mouse.lLastY=0;
    USHORT mask=RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_LEFT_BUTTON_UP|RI_MOUSE_MIDDLE_BUTTON_DOWN|RI_MOUSE_MIDDLE_BUTTON_UP|RI_MOUSE_WHEEL;
    if(fpActive)mask|=RI_MOUSE_RIGHT_BUTTON_DOWN|RI_MOUSE_RIGHT_BUTTON_UP;
    mouse.usButtonFlags&=~mask;
    if(wheelEvt)mouse.usButtonData=0;
    ++filteredPackets;
   }
  }
  else if(phoneModeActive.load()&&Focused()){
   // HypnoWorker 1.4 exact UX: while in Hypnosis Phone Mode, camera rotation stays LOCKED
   // (WASD keyboard still walks freely, right-click toggles back out to mouse look!)
   mouse.lLastX=mouse.lLastY=0;
   const USHORT mask=RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_LEFT_BUTTON_UP|RI_MOUSE_RIGHT_BUTTON_DOWN|RI_MOUSE_RIGHT_BUTTON_UP;
   mouse.usButtonFlags&=~mask;
   ++filteredPackets;
  }
  return true;
 }
 return false;
}
inline UINT WINAPI Data(HRAWINPUT handle,UINT command,LPVOID data,PUINT size,UINT header){
 UINT capacity=size?*size:0;UINT result=nextData?nextData(handle,command,data,size,header):UINT(-1);
 if(command==RID_INPUT&&data&&header==sizeof(RAWINPUTHEADER)&&result!=UINT(-1)&&result<=capacity&&result>=sizeof(RAWINPUTHEADER))ProcessRaw(*static_cast<RAWINPUT*>(data),result,OwnInput(),blocked||toggleHeld||toggleRequests.load()>0,GetTickCount64());
 return result;
}
inline UINT WINAPI Buffer(PRAWINPUT data,PUINT size,UINT header){
 UINT capacity=size?*size:0;UINT count=nextBuffer?nextBuffer(data,size,header):UINT(-1);
 if(data&&header==sizeof(RAWINPUTHEADER)&&count!=UINT(-1)){
  size_t offset=0;bool own=OwnInput(),suppress=blocked||toggleHeld||toggleRequests.load()>0;auto now=GetTickCount64();
  for(UINT i=0;i<count&&offset+sizeof(RAWINPUTHEADER)<=capacity;++i){auto& input=*reinterpret_cast<RAWINPUT*>(reinterpret_cast<BYTE*>(data)+offset);size_t bytes=input.header.dwSize;if(bytes<sizeof(RAWINPUTHEADER)||bytes>capacity-offset)break;ProcessRaw(input,bytes,own,suppress,now);offset+=(bytes+sizeof(void*)-1)&~(sizeof(void*)-1);}
 }
 return count;
}
inline bool Install(const BE_HookChainApiV1* hooks,const char* id){
 if(ready)return true;if(!hooks||!hooks->create||!hooks->disable)return false;api=hooks;auto module=GetModuleHandleW(L"user32.dll");
 auto data=module?GetProcAddress(module,"GetRawInputData"):nullptr;auto buffer=module?GetProcAddress(module,"GetRawInputBuffer"):nullptr;
 if(!data||!buffer)return false;
 if(hooks->create(hooks->context,id,reinterpret_cast<void*>(data),reinterpret_cast<void*>(&Data),reinterpret_cast<void**>(&nextData),&dataHook)!=BE_Result_Ok)return false;
 if(hooks->create(hooks->context,id,reinterpret_cast<void*>(buffer),reinterpret_cast<void*>(&Buffer),reinterpret_cast<void**>(&nextBuffer),&bufferHook)!=BE_Result_Ok){hooks->disable(hooks->context,dataHook);dataHook=0;return false;}
 ready=true;return true;
}
template<class Read> inline bool PresetDown(int index,Read read){if(index<0||index>=9)return false;const bool camera=enabled.load(),noNumpad=NoNumpadActive();return (read(VK_NUMPAD1+index)&0x8000)!=0||(camera&&keys[VK_NUMPAD1+index].load())||((camera||noNumpad)&&(keys['1'+index].load()||(read('1'+index)&0x8000)!=0));}
// Polling remains available when the game does not deliver raw keyboard events.
template<class Read> inline void Poll(Read read,bool own,ULONGLONG now){
 for(int key=1;key<256;++key){bool down=(read(key)&0x8000)!=0;auto at=rawAt[key].load();keys[key]=at&&now-at<250?rawKeys[key].load():down;}
 const int key=hotkey.load();
 ObserveShortcut(key,(read(key)&0x8000)!=0,own,now,false);
 const bool focusedNow=Focused();
 ObserveRightClickHypnoToggle((read(VK_RBUTTON)&0x8000)!=0,focusedNow,now,false);
 ObservePanelToggle(VK_F1,(read(VK_F1)&0x8000)!=0,focusedNow,now,false);
 ObservePanelToggle(VK_NUMPAD0,(read(VK_NUMPAD0)&0x8000)!=0,focusedNow,now,false);
 ObservePanelToggle(VK_INSERT,(read(VK_INSERT)&0x8000)!=0,focusedNow,now,false);
 if(NoNumpadActive())ObservePanelToggle('0',(read('0')&0x8000)!=0,focusedNow,now,false);
 bool escape=keys[VK_ESCAPE].load();if(escape&&!escapeHeld.exchange(escape)&&enabled&&own)escapeRequested=true;else escapeHeld=escape;
}
inline DWORD WINAPI Run(void*){
 MSG message{};PeekMessageW(&message,nullptr,0,0,PM_NOREMOVE);auto timer=SetTimer(nullptr,0,10,nullptr);const int key=hotkey.load();ObserveShortcut(key,(GetAsyncKeyState(key)&0x8000)!=0,false,GetTickCount64(),false);POINT last{};GetCursorPos(&last);if(started)SetEvent(started);
 while(GetMessageW(&message,nullptr,0,0)>0){if(message.message==WM_TIMER){auto now=GetTickCount64();bool own=OwnInput();Poll([](int key){return GetAsyncKeyState(key);},own,now);if(enabled&&!Focused()){focusLost=true;ClearMotion();}POINT point{};GetCursorPos(&point);const int pdx=point.x-last.x,pdy=point.y-last.y;const bool fpHypno=fpActive&&Focused()&&!InteractionPanel::MouseOver();if(((own&&enabled&&keys[VK_RBUTTON])||(fpHypno&&(keys[VK_RBUTTON]||keys[VK_LBUTTON])))&&(InteractionPanel::Editing()||now-lastMouse.load()>250)){mouseX+=pdx;mouseY+=pdy;}if(orbitActive&&Focused()&&!InteractionPanel::MouseOver()&&(keys[VK_LBUTTON]||keys[VK_MBUTTON])&&(InteractionPanel::Editing()||now-lastMouse.load()>250)){orbitDx+=pdx;orbitDy+=pdy;}last=point;}else{TranslateMessage(&message);DispatchMessageW(&message);}}
 if(timer)KillTimer(nullptr,timer);return 0;
}
inline void Start(){if(!worker){started=CreateEventW(nullptr,TRUE,FALSE,nullptr);worker=CreateThread(nullptr,0,Run,nullptr,0,&workerId);if(worker&&started)WaitForSingleObject(started,2000);}}
inline void Stop(){enabled=blocked=false;if(worker){if(started)WaitForSingleObject(started,2000);PostThreadMessageW(workerId,WM_QUIT,0,0);WaitForSingleObject(worker,INFINITE);CloseHandle(worker);worker=nullptr;workerId=0;}if(started){CloseHandle(started);started=nullptr;}if(api){if(dataHook)api->disable(api->context,dataHook);if(bufferHook)api->disable(api->context,bufferHook);}api=nullptr;dataHook=bufferHook=0;ready=false;Clear();}
}
