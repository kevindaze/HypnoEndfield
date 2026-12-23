constexpr int OpenData=102,OpenLog=103,OpenMods=104,OpenGuide=105,Language=106,VrModeToggle=107,NoNumpadToggle=108,CheckUpdate=109;
constexpr COLORREF Background=RGB(15,21,29),Sidebar=RGB(22,30,40),Panel=RGB(19,27,37);
constexpr COLORREF Foreground=RGB(234,240,246),Muted=RGB(158,178,196),Accent=RGB(249,174,108),VrAccent=RGB(46,138,148),ErrorColor=RGB(255,120,120);

struct PasswordDialogState {
 HWND edit=nullptr,showToggle=nullptr,okBtn=nullptr,cancelBtn=nullptr;
 HBRUSH bgBrush=nullptr,panelBrush=nullptr;
 HFONT font=nullptr,boldFont=nullptr;
 std::wstring prompt,errorText,showLabel,okLabel,cancelLabel;
 int dpi=96;
 bool accepted=false;
 bool finished=false;
 std::string passwordUtf8;
 int Scale(int v)const{return MulDiv(v,dpi,96);}
};

LRESULT CALLBACK PasswordDialogProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
 auto* st=reinterpret_cast<PasswordDialogState*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
 if(msg==WM_NCCREATE){
  st=static_cast<PasswordDialogState*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
  SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(st));
 }
 if(!st)return DefWindowProcW(hwnd,msg,wp,lp);
 switch(msg){
  case WM_CREATE:{
   st->dpi=GetDpiForWindow(hwnd);
   st->bgBrush=CreateSolidBrush(Background);
   st->panelBrush=CreateSolidBrush(Panel);
   st->font=CreateFontW(-st->Scale(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft JhengHei UI");
   st->boldFont=CreateFontW(-st->Scale(14),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft JhengHei UI");
   RECT rc{};GetClientRect(hwnd,&rc);
   const int pad=st->Scale(22);
   const int w=rc.right-pad*2;
   const int editY=st->Scale(st->errorText.empty()?84:112);
   st->edit=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",
    WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_PASSWORD|ES_AUTOHSCROLL,
    pad,editY,w,st->Scale(34),hwnd,reinterpret_cast<HMENU>(201),nullptr,nullptr);
   st->showToggle=CreateWindowW(L"BUTTON",st->showLabel.c_str(),
    WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,
    pad,editY+st->Scale(44),w,st->Scale(24),hwnd,reinterpret_cast<HMENU>(202),nullptr,nullptr);
   const int btnW=st->Scale(106),btnH=st->Scale(36),btnY=rc.bottom-st->Scale(54);
   st->okBtn=CreateWindowW(L"BUTTON",st->okLabel.c_str(),
    WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON|BS_OWNERDRAW,
    rc.right-pad-btnW*2-st->Scale(12),btnY,btnW,btnH,hwnd,reinterpret_cast<HMENU>(IDOK),nullptr,nullptr);
   st->cancelBtn=CreateWindowW(L"BUTTON",st->cancelLabel.c_str(),
    WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
    rc.right-pad-btnW,btnY,btnW,btnH,hwnd,reinterpret_cast<HMENU>(IDCANCEL),nullptr,nullptr);
   for(HWND c:{st->edit,st->showToggle,st->okBtn,st->cancelBtn}){
    if(c)SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(st->font),TRUE);
   }
   SendMessageW(st->edit,EM_LIMITTEXT,256,0);
   SetFocus(st->edit);
   return 0;
  }
  case WM_PAINT:{
   PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);
   RECT rc{};GetClientRect(hwnd,&rc);
   FillRect(dc,&rc,st->bgBrush);
   SetBkMode(dc,TRANSPARENT);
   const int pad=st->Scale(22);
   SelectObject(dc,st->font);
   SetTextColor(dc,Foreground);
   RECT pr{pad,st->Scale(18),rc.right-pad,st->Scale(80)};
   DrawTextW(dc,st->prompt.c_str(),-1,&pr,DT_LEFT|DT_WORDBREAK);
   if(!st->errorText.empty()){
    SelectObject(dc,st->boldFont);
    SetTextColor(dc,ErrorColor);
    RECT er{pad,st->Scale(76),rc.right-pad,st->Scale(108)};
    DrawTextW(dc,st->errorText.c_str(),-1,&er,DT_LEFT|DT_WORDBREAK);
   }
   EndPaint(hwnd,&ps);
   return 0;
  }
  case WM_CTLCOLOREDIT:{
   HDC dc=reinterpret_cast<HDC>(wp);
   SetTextColor(dc,Foreground);SetBkColor(dc,Panel);
   return reinterpret_cast<LRESULT>(st->panelBrush);
  }
  case WM_CTLCOLORSTATIC:
  case WM_CTLCOLORBTN:{
   HDC dc=reinterpret_cast<HDC>(wp);
   SetTextColor(dc,Muted);SetBkColor(dc,Background);
   return reinterpret_cast<LRESULT>(st->bgBrush);
  }
  case WM_DRAWITEM:{
   const auto* item=reinterpret_cast<DRAWITEMSTRUCT*>(lp);
   const bool primary=(item->CtlID==IDOK);
   COLORREF col=primary?Accent:RGB(43,55,70);
   if(item->itemState&ODS_SELECTED)col=primary?RGB(227,145,77):RGB(60,75,91);
   HBRUSH b=CreateSolidBrush(col);FillRect(item->hDC,&item->rcItem,b);DeleteObject(b);
   wchar_t text[64]{};GetWindowTextW(item->hwndItem,text,64);
   SelectObject(item->hDC,st->font);SetBkMode(item->hDC,TRANSPARENT);
   SetTextColor(item->hDC,primary?Background:Foreground);
   RECT r=item->rcItem;DrawTextW(item->hDC,text,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
   if(item->itemState&ODS_FOCUS){InflateRect(&r,-3,-3);DrawFocusRect(item->hDC,&r);}
   return TRUE;
  }
  case WM_COMMAND:{
   const int cid=LOWORD(wp);
   if(cid==202&&HIWORD(wp)==BN_CLICKED){
    const bool show=(SendMessageW(st->showToggle,BM_GETCHECK,0,0)==BST_CHECKED);
    SendMessageW(st->edit,EM_SETPASSWORDCHAR,show?0:L'●',0);
    InvalidateRect(st->edit,nullptr,TRUE);
    return 0;
   }
   if(cid==IDOK){
    wchar_t buf[300]{};
    const int len=GetWindowTextW(st->edit,buf,static_cast<int>(std::size(buf)));
    std::wstring w(buf,len>0?static_cast<size_t>(len):0);
    SecureZeroMemory(buf,sizeof(buf));
    std::string u8=EaiUpdater::TrimAscii(EaiUpdater::WideToUtf8(w));
    EaiUpdater::WipeWideString(w);
    if(u8.empty()){
     MessageBeep(MB_ICONWARNING);
     SetFocus(st->edit);
     return 0;
    }
    st->passwordUtf8=std::move(u8);
    st->accepted=true;
    st->finished=true;
    DestroyWindow(hwnd);
    return 0;
   }
   if(cid==IDCANCEL){
    st->accepted=false;
    st->finished=true;
    DestroyWindow(hwnd);
    return 0;
   }
   break;
  }
  case WM_CLOSE:
   st->accepted=false;
   st->finished=true;
   DestroyWindow(hwnd);
   return 0;
  case WM_DESTROY:
   if(st->bgBrush){DeleteObject(st->bgBrush);st->bgBrush=nullptr;}
   if(st->panelBrush){DeleteObject(st->panelBrush);st->panelBrush=nullptr;}
   if(st->font){DeleteObject(st->font);st->font=nullptr;}
   if(st->boldFont){DeleteObject(st->boldFont);st->boldFont=nullptr;}
   return 0;
 }
 return DefWindowProcW(hwnd,msg,wp,lp);
}

bool PromptWorkerPasswordDialog(HWND owner,Locale locale,const std::wstring& prompt,const std::wstring& errorText,std::string& outPassword){
 outPassword.clear();
 static bool registered=false;
 const wchar_t* cls=L"EAI.Updater.PasswordDialog";
 if(!registered){
  WNDCLASSW wc{};wc.lpfnWndProc=PasswordDialogProc;wc.hInstance=GetModuleHandleW(nullptr);
  wc.lpszClassName=cls;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
  RegisterClassW(&wc);
  registered=true;
 }
 PasswordDialogState st{};
 st.dpi=owner?GetDpiForWindow(owner):96;
 st.prompt=prompt;
 st.errorText=errorText;
 st.showLabel=locale==Locale::Japanese?L"パスワードを表示":locale==Locale::English?L"Show password":L"顯示密碼";
 st.okLabel=locale==Locale::Japanese?L"ログイン":locale==Locale::English?L"Sign In":L"登入";
 st.cancelLabel=locale==Locale::Japanese?L"キャンセル":locale==Locale::English?L"Cancel":L"取消";
 const wchar_t* title=locale==Locale::Japanese?L"アクセスパスワードを入力":locale==Locale::English?L"Update Access Password":L"輸入更新站存取密碼";

 const int dlgW=st.Scale(460);
 const int dlgH=st.Scale(errorText.empty()?242:270);
 RECT pr{};
 int x=CW_USEDEFAULT,y=CW_USEDEFAULT;
 if(owner&&GetWindowRect(owner,&pr)){
  x=pr.left+((pr.right-pr.left)-dlgW)/2;
  y=pr.top+((pr.bottom-pr.top)-dlgH)/2;
 }
 EnableWindow(owner,FALSE);
 HWND dlg=CreateWindowExW(WS_EX_DLGMODALFRAME,cls,title,
  WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,
  x,y,dlgW,dlgH,owner,nullptr,GetModuleHandleW(nullptr),&st);
 if(!dlg){
  EnableWindow(owner,TRUE);
  return false;
 }
 ShowWindow(dlg,SW_SHOW);
 UpdateWindow(dlg);
 MSG msg{};
 while(!st.finished&&GetMessageW(&msg,nullptr,0,0)>0){
  if(msg.message==WM_KEYDOWN&&msg.wParam==VK_ESCAPE){
   SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
   continue;
  }
  if(msg.message==WM_KEYDOWN&&msg.wParam==VK_RETURN){
   SendMessageW(dlg,WM_COMMAND,IDOK,0);
   continue;
  }
  if(!IsDialogMessageW(dlg,&msg)){
   TranslateMessage(&msg);
   DispatchMessageW(&msg);
  }
 }
 EnableWindow(owner,TRUE);
 SetForegroundWindow(owner);
 if(st.accepted){
  outPassword=std::move(st.passwordUtf8);
  EaiUpdater::WipeString(st.passwordUtf8);
  return true;
 }
 EaiUpdater::WipeString(st.passwordUtf8);
 return false;
}

struct LauncherWindow {
 Launcher& model;
 HWND path=nullptr,launchButton=nullptr,vrModeButton=nullptr,noNumpadButton=nullptr,browseButton=nullptr,updateButton=nullptr,log=nullptr,language=nullptr;
 HBRUSH background=CreateSolidBrush(Background),panel=CreateSolidBrush(Panel);
 HFONT regular=nullptr,heading=nullptr,brand=nullptr;
 int dpi=96;
 int lastDownloadPct=-1;
 size_t modCount=0;
 std::chrono::steady_clock::time_point lastModScan{};
 enum class Status {Ready,Launching,Loaded,LaunchFailed,Error};
 Status status=Status::Ready;
 std::wstring messages,hostLog;
 explicit LauncherWindow(Launcher& value):model(value){
  if(!model.updatedNotice.empty()){
   messages=std::wstring(Tr(L"已自動更新至最新版本 v",L"Updated automatically to v",L"最新バージョンに自動更新しました：v"))+model.updatedNotice+Tr(L"！",L"!",L"！");
  }
 }
 ~LauncherWindow(){DeleteObject(background);DeleteObject(panel);DeleteObject(regular);DeleteObject(heading);DeleteObject(brand);}
 const wchar_t* Tr(const wchar_t* zh,const wchar_t* en,const wchar_t* ja)const{return model.locale==Locale::Japanese?ja:model.locale==Locale::English?en:zh;}
 std::wstring UpdateButtonLabel()const{
  if(model.updateDownload){
   const int pct=model.updateDownload->progress.load(std::memory_order_relaxed);
   if(pct>=100)return Tr(L"解壓縮更新…",L"Extracting…",L"展開中…");
   return std::wstring(Tr(L"下載更新 ",L"Downloading ",L"更新DL "))+std::to_wstring(pct)+L"%…";
  }
  if(model.updateLogin)return Tr(L"驗證密碼中…",L"Signing in…",L"認証中…");
  if(model.updateCheck)return Tr(L"檢查更新中…",L"Checking…",L"確認中…");
  if(model.hasUpdate){
   const auto ver=Wide(model.latestRelease.version.c_str());
   if(model.locale==Locale::Japanese)return L"v"+ver+L" に更新";
   if(model.locale==Locale::English)return L"Update to v"+ver;
   return L"更新至 v"+ver;
  }
  return Tr(L"檢查更新",L"Check for Updates",L"アップデート確認");
 }
 void RefreshUpdateButton(){
  if(!updateButton)return;
  const auto label=UpdateButtonLabel();
  SetWindowTextW(updateButton,label.c_str());
  InvalidateRect(updateButton,nullptr,FALSE);
 }
 void OpenReleasePage(HWND window,const std::string& url){
  const std::wstring target=url.starts_with("https://")?Wide(url.c_str()):std::wstring(EaiUpdater::kDownloadSiteUrl);
  ShellExecuteW(window,L"open",target.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
 }
 void StartWorkerLogin(HWND /*window*/,std::string password,bool manual,bool resumeDownload){
  if(model.updateLogin||model.updateCheck||model.updateDownload||model.launch.valid()){
   EaiUpdater::WipeString(password);
   return;
  }
  auto state=std::make_shared<UpdateLoginState>();
  state->manual=manual;
  state->resumeDownload=resumeDownload;
  model.updateLogin=state;
  messages=Tr(L"正在驗證更新站存取密碼…",L"Verifying update site access password…",L"更新サイトのアクセスパスワードを認証中…");
  RefreshUpdateButton();
  RefreshLog();
  std::thread([state,pw=std::move(password)]() mutable {
   state->status=EaiUpdater::LoginWorkerSession(pw,L"EndfieldAnimationImporter/" EAI_VERSION_W,state->sessionCookie,state->error);
   EaiUpdater::WipeString(pw);
   state->done.store(true,std::memory_order_release);
  }).detach();
 }
 void RequestPasswordAndLogin(HWND window,bool manual,bool resumeDownload,const std::wstring& prompt,const std::wstring& errorText){
  if(model.updateLogin||model.updateCheck||model.updateDownload||model.launch.valid())return;
  std::string password;
  if(!PromptWorkerPasswordDialog(window,model.locale,prompt,errorText,password)){
   EaiUpdater::WipeString(password);
   if(manual){
    messages=Tr(L"已取消登入更新站。",L"Update sign-in cancelled.",L"更新サイトへのログインをキャンセルしました。");
    RefreshLog();
   }
   RefreshUpdateButton();
   return;
  }
  StartWorkerLogin(window,std::move(password),manual,resumeDownload);
 }
 void StartUpdateCheck(HWND window,bool manual,bool autoDownloadIfNewer=false){
  if(model.updateLogin||model.updateCheck||model.updateDownload||model.launch.valid())return;
  std::string sessionCookie=EaiUpdater::LoadSessionCookie(model.sessionPath);
  if(sessionCookie.empty()){
   if(!manual){
    messages=Tr(L"尚未登入更新站：點擊左側「檢查更新」並輸入最新存取密碼即可檢查新版。",
                L"Not signed in to the update site: click Check for Updates and enter the latest access password.",
                L"更新サイト未ログイン：左側の「アップデート確認」から最新アクセスパスワードを入力してください。");
    RefreshLog();
    return;
   }
   RequestPasswordAndLogin(window,true,autoDownloadIfNewer,
    Tr(L"請輸入最新存取密碼以檢查與下載更新：",
       L"Please enter the latest access password to check for updates:",
       L"アップデートを確認するには最新のアクセスパスワードを入力してください："),
    L"");
   return;
  }
  auto state=std::make_shared<UpdateCheckState>();
  state->manual=manual;
  state->autoDownloadIfNewer=autoDownloadIfNewer;
  model.updateCheck=state;
  if(manual){
   messages=Tr(L"正在檢查更新…",L"Checking for updates…",L"アップデートを確認中…");
   RefreshLog();
  }
  RefreshUpdateButton();
  std::thread([state,cookie=std::move(sessionCookie)]() mutable {
   state->status=EaiUpdater::CheckLatestRelease(EAI_VERSION_A,cookie,L"EndfieldAnimationImporter/" EAI_VERSION_W,state->release,state->hasUpdate,state->error);
   EaiUpdater::WipeString(cookie);
   state->done.store(true,std::memory_order_release);
  }).detach();
 }
 void StartUpdateDownload(HWND window){
  if(model.updateLogin||model.updateDownload||model.launch.valid())return;
  if(EaiUpdater::IsProcessRunning(L"Endfield.exe")){
   MessageBoxW(window,
    Tr(L"偵測到遊戲（Endfield.exe）正在執行中。\n請先關閉遊戲後再進行自動更新。",
       L"Endfield.exe is currently running.\nPlease close the game before updating.",
       L"ゲーム（Endfield.exe）が実行中です。\nゲームを終了してから自動更新を実行してください。"),
    Tr(L"請先關閉遊戲",L"Close Game First",L"ゲームを終了してください"),MB_OK|MB_ICONWARNING);
   return;
  }
  if(model.latestRelease.downloadUrl.empty()){
   OpenReleasePage(window,model.latestRelease.htmlUrl);
   return;
  }
  std::string sessionCookie=EaiUpdater::LoadSessionCookie(model.sessionPath);
  if(sessionCookie.empty()){
   RequestPasswordAndLogin(window,true,true,
    Tr(L"存取憑證已失效，請輸入最新存取密碼後繼續下載：",
       L"Your session expired. Enter the latest access password to continue downloading:",
       L"セッションの有効期限が切れました。最新のアクセスパスワードを入力してダウンロードを続行してください："),
    L"");
   return;
  }
  auto state=std::make_shared<UpdateDownloadState>();
  state->version=model.latestRelease.version;
  state->htmlUrl=model.latestRelease.htmlUrl;
  model.updateDownload=state;
  lastDownloadPct=-1;
  EnableWindow(launchButton,FALSE);EnableWindow(vrModeButton,FALSE);EnableWindow(noNumpadButton,FALSE);EnableWindow(browseButton,FALSE);EnableWindow(updateButton,FALSE);
  messages=std::wstring(Tr(L"正在下載新版本 v",L"Downloading update v",L"新バージョンをダウンロード中：v"))+Wide(state->version.c_str())+Tr(L"，完成後將自動套用並重啟啟動器…",L". The launcher will apply and restart automatically…",L"。完了後に自動適用して再起動します…");
  RefreshUpdateButton();
  RefreshLog();
  const auto local=LocalData();
  const auto downloadUrl=EaiUpdater::Utf8ToWide(model.latestRelease.downloadUrl);
  const auto expectedSize=model.latestRelease.assetSize;
  const auto version=model.latestRelease.version;
  const auto pid=GetCurrentProcessId();
  std::thread([state,local,downloadUrl,expectedSize,version,pid,cookie=std::move(sessionCookie)]() mutable {
   const auto updatesDir=EaiPaths::AppDataDir(local)/L"Updates";
   const auto zipPath=updatesDir/(L"download-"+EaiUpdater::Utf8ToWide(version)+L".zip");
   const auto extractDir=updatesDir/(L"stage-"+EaiUpdater::Utf8ToWide(version)+L"-"+std::to_wstring(pid))/L"extracted";
   std::string err;
   const auto dlStatus=EaiUpdater::DownloadFileHttps(downloadUrl,zipPath,cookie,L"EndfieldAnimationImporter/" EAI_VERSION_W,expectedSize,state->progress,err);
   EaiUpdater::WipeString(cookie);
   state->status=dlStatus;
   bool ok=(dlStatus==EaiUpdater::AuthHttpStatus::Ok);
   if(ok)ok=EaiUpdater::ExtractZipArchive(zipPath,extractDir,err);
   if(ok){
    const auto root=EaiUpdater::ResolveStagedPackageRoot(extractDir);
    if(root.empty()){
     ok=false;
     err="更新壓縮檔內容不完整（缺少必要程式檔案）";
    }else{
     state->stagedRoot=root;
    }
   }
   state->ok=ok;
   state->error=std::move(err);
   state->done.store(true,std::memory_order_release);
  }).detach();
 }
 void PromptAndRunUpdate(HWND window){
  if(!model.hasUpdate||model.updateLogin||model.updateDownload||model.launch.valid())return;
  const auto newVer=Wide(model.latestRelease.version.c_str());
  std::wstring prompt=model.locale==Locale::Japanese
   ?(L"新しいバージョンが利用可能です：v"+newVer+L"（現在：v" EAI_VERSION_W L"）")
   :model.locale==Locale::English
    ?(L"A new version is available: v"+newVer+L" (Current: v" EAI_VERSION_W L")")
    :(L"發現新版本：v"+newVer+L"（目前版本：v" EAI_VERSION_W L"）");
  if(!model.latestRelease.notes.empty()){
   prompt+=L"\n\n"+Wide(model.latestRelease.notes.c_str());
  }
  if(model.latestRelease.downloadUrl.empty()){
   prompt+=Tr(L"\n\n是否開啟下載站手動下載？",L"\n\nOpen the download site in your browser?",L"\n\nダウンロードサイトをブラウザで開きますか？");
   if(MessageBoxW(window,prompt.c_str(),Tr(L"發現新版本",L"Update Available",L"アップデートがあります"),MB_YESNO|MB_ICONINFORMATION)==IDYES){
    OpenReleasePage(window,model.latestRelease.htmlUrl);
   }
   return;
  }
  prompt+=Tr(
   L"\n\n[是] 立即自動下載並更新（保留您所有自訂外型 mod，並同步更新內建 Ryu Endmin EFMI）\n[否] 開啟下載站頁面手動下載\n[取消] 稍後再說",
   L"\n\n[Yes] Download and update automatically (keeps all your custom appearance mods and updates bundled Ryu Endmin EFMI)\n[No] Open the download site in browser\n[Cancel] Later",
   L"\n\n[はい] 自動ダウンロードして更新（導入済みの外見 Mod はすべて保持し、同梱の Ryu Endmin EFMI のみ更新）\n[いいえ] ダウンロードサイトをブラウザで開く\n[キャンセル] 後で");
  const int choice=MessageBoxW(window,prompt.c_str(),Tr(L"發現新版本",L"Update Available",L"アップデートがあります"),MB_YESNOCANCEL|MB_ICONINFORMATION);
  if(choice==IDYES)StartUpdateDownload(window);
  else if(choice==IDNO)OpenReleasePage(window,model.latestRelease.htmlUrl);
 }
 const wchar_t* StatusText()const{
  switch(status){
  case Status::Launching:return Tr(L"啟動中",L"Launching",L"起動中");
  case Status::Loaded:return Tr(L"宿主已載入",L"Host loaded",L"ホスト読み込み完了");
  case Status::LaunchFailed:return Tr(L"啟動失敗",L"Launch failed",L"起動失敗");
  case Status::Error:return Tr(L"操作失敗",L"Operation failed",L"操作失敗");
  default:return Tr(L"準備就緒",L"Ready",L"準備完了");
  }
 }
 void Localize(HWND window){
  SetWindowTextW(browseButton,Tr(L"選擇遊戲…",L"Browse…",L"ゲームを選択…"));
  SetWindowTextW(launchButton,model.vrMode?Tr(L"以 VR 模式啟動",L"Launch in VR",L"VR モードで起動"):Tr(L"啟動遊戲",L"Launch Game",L"ゲームを起動"));
  SetWindowTextW(vrModeButton,model.vrMode?Tr(L"☑ VR 模式（OpenXR）",L"☑ VR Mode (OpenXR)",L"☑ VR モード (OpenXR)"):Tr(L"☐ VR 模式（OpenXR）",L"☐ VR Mode (OpenXR)",L"☐ VR モード (OpenXR)"));
  SetWindowTextW(noNumpadButton,model.noNumpadMode?Tr(L"☑ 無小鍵盤模式",L"☑ No-Numpad Mode",L"☑ テンキーレスモード"):Tr(L"☐ 無小鍵盤模式",L"☐ No-Numpad Mode",L"☐ テンキーレスモード"));
  SetWindowTextW(GetDlgItem(window,OpenData),Tr(L"開啟資料目錄",L"Open Data Folder",L"データフォルダーを開く"));
  SetWindowTextW(GetDlgItem(window,OpenLog),Tr(L"開啟日誌目錄",L"Open Logs",L"ログフォルダーを開く"));
  SetWindowTextW(GetDlgItem(window,OpenMods),Tr(L"開啟 mod 資料夾",L"Open mod Folder",L"mod フォルダーを開く"));
  SetWindowTextW(GetDlgItem(window,OpenGuide),Tr(L"外型安裝指南",L"Appearance Mod Guide",L"外見 Mod 導入ガイド"));
  RefreshUpdateButton();
  RefreshLog();
  RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
 }
 void ShowGuide(HWND window){
  MessageBoxW(window,Tr(
   L"1. 在啟動器點「開啟 mod 資料夾」。\n"
   L"2. 將每個外型模組解壓到 mod 裡的個別子資料夾，保留原有檔案和目錄結構。\n"
   L"3. 從 EAI 啟動遊戲。進入遊戲後按 Num0 開啟 EAI 面板。\n\n"
   L"F10 重載 EFMI。F11 切換外型模組顯示。\n"
   L"若要保留 EAI 的外部模型調整，請在「外部模型調整」按「保存設定」。",
   L"1. Click Open mod Folder in the launcher.\n"
   L"2. Extract each appearance mod into its own subfolder under mod. Keep its original files and folders.\n"
   L"3. Start the game from EAI. In the game, press Num0 to open the EAI panel.\n\n"
   L"F10 reloads EFMI. F11 toggles appearance mod display.\n"
   L"To keep EAI appearance adjustments, select Save Settings in External Models.",
   L"1. 「mod フォルダーを開く」を押します。\n2. 各外見 Mod を mod 内の個別のフォルダーに展開し、元のファイル構成を保ちます。\n3. EAI からゲームを起動し、テンキーの 0 でパネルを開きます。\n\nF10 で EFMI を再読み込みし、F11 で外見 Mod の表示を切り替えます。\n調整値を保存するには「外見モデル調整」で「設定を保存」を押します。"),
   Tr(L"外型安裝指南",L"Appearance Mod Guide",L"外見 Mod 導入ガイド"),MB_OK|MB_ICONINFORMATION);
  if(!model.guideSeen){SaveLauncherSettings(model.settings,model.game,true,model.vrMode,model.noNumpadMode);model.guideSeen=true;}
 }
 int Scale(int value)const{return MulDiv(value,dpi,96);}
 void Fonts(HWND window){
  dpi=GetDpiForWindow(window);
  DeleteObject(regular);DeleteObject(heading);DeleteObject(brand);
  regular=CreateFontW(-Scale(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft JhengHei UI");
  heading=CreateFontW(-Scale(28),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft JhengHei UI");
  brand=CreateFontW(-Scale(46),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  for(auto control:{path,launchButton,vrModeButton,noNumpadButton,browseButton,updateButton,log,language})if(control)SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(regular),TRUE);
 }
 HWND Button(HWND parent,const wchar_t* label,int id){
  return CreateWindowW(L"BUTTON",label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),nullptr,nullptr);
 }
 void Layout(HWND window){
  RECT r{};GetClientRect(window,&r);
  const int x=Scale(252),right=r.right-Scale(28),width=right-x;
  MoveWindow(path,x,Scale(148),width-Scale(116),Scale(38),TRUE);
  MoveWindow(browseButton,right-Scale(104),Scale(148),Scale(104),Scale(38),TRUE);
  MoveWindow(launchButton,x,Scale(210),Scale(152),Scale(42),TRUE);
  MoveWindow(vrModeButton,x+Scale(164),Scale(210),Scale(192),Scale(42),TRUE);
  MoveWindow(noNumpadButton,x+Scale(368),Scale(210),Scale(196),Scale(42),TRUE);
  MoveWindow(GetDlgItem(window,OpenData),Scale(20),Scale(238),Scale(180),Scale(38),TRUE);
  MoveWindow(GetDlgItem(window,OpenLog),Scale(20),Scale(286),Scale(180),Scale(38),TRUE);
  MoveWindow(GetDlgItem(window,OpenMods),Scale(20),Scale(334),Scale(180),Scale(38),TRUE);
  MoveWindow(GetDlgItem(window,OpenGuide),Scale(20),Scale(382),Scale(180),Scale(38),TRUE);
  MoveWindow(language,Scale(20),Scale(454),Scale(180),Scale(104),TRUE);
  MoveWindow(updateButton,Scale(20),Scale(498),Scale(180),Scale(38),TRUE);
  const int logTop=std::max(Scale(390),int(r.bottom)-Scale(225));
  MoveWindow(log,x+Scale(16),logTop+Scale(43),width-Scale(32),std::max(Scale(70),int(r.bottom)-logTop-Scale(80)),TRUE);
  InvalidateRect(window,nullptr,TRUE);
 }
 void Text(HDC dc,const std::wstring& text,int x,int y,int width,int height,HFONT font,COLORREF color,UINT flags=DT_LEFT|DT_WORDBREAK){
  SelectObject(dc,font);SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
  RECT rect{Scale(x),Scale(y),Scale(x+width),Scale(y+height)};
  DrawTextW(dc,text.c_str(),-1,&rect,flags);
 }
 void Paint(HWND window){
  PAINTSTRUCT ps{};auto dc=BeginPaint(window,&ps);
  RECT rect{};GetClientRect(window,&rect);FillRect(dc,&rect,background);
  const int width=MulDiv(rect.right,96,dpi),height=MulDiv(rect.bottom,96,dpi);
  auto side=CreateSolidBrush(Sidebar);RECT sideRect{0,0,Scale(220),rect.bottom};FillRect(dc,&sideRect,side);DeleteObject(side);
  Text(dc,L"EAI",20,42,180,70,brand,Accent);
  Text(dc,L"EndfieldAnimation\nImporter",20,119,185,52,regular,Foreground);
  auto selected=CreateSolidBrush(RGB(43,55,70));RECT nav{Scale(20),Scale(182),Scale(200),Scale(220)};
  FillRect(dc,&nav,selected);DeleteObject(selected);
  Text(dc,Tr(L"遊戲啟動",L"Game Launcher",L"ゲーム起動"),34,191,155,24,regular,Accent);
  Text(dc,Tr(L"語言",L"Language",L"言語"),20,431,180,24,regular,Muted);
  Text(dc,Tr(L"版本 " EAI_VERSION_W,L"Version " EAI_VERSION_W,L"バージョン " EAI_VERSION_W),20,height-64,180,24,regular,Muted);
  Text(dc,L"Windows x64",20,height-40,180,24,regular,Muted);
  Text(dc,Tr(L"啟動遊戲",L"Launch Game",L"ゲームを起動"),252,30,width-390,40,heading,Foreground);
  Text(dc,L"HypnoEndfield  ·  " EAI_VERSION_W,252,79,width-300,24,regular,Muted);
  Text(dc,Tr(L"遊戲路徑",L"Game Path",L"ゲームのパス"),252,120,300,24,regular,Foreground);
  Text(dc,StatusText(),width-190,40,160,40,regular,model.launch.valid()?Accent:Muted,DT_RIGHT|DT_WORDBREAK);
  std::wstring hint=model.vrMode
   ?Tr(L"VR 模式已啟用：請先開啟 SteamVR / VDXR。進入遊戲後按 F8 啟動／關閉 VR 串流，F7 視角置中，Num0 開啟 EAI 面板。",
       L"VR Mode enabled: start SteamVR / VDXR first. In-game press F8 to toggle VR, F7 to recenter, Num0 for EAI panel.",
       L"VR モード有効：先に SteamVR / VDXR を起動してください。ゲーム内で F8 で VR 切替、F7 で中央リセット、Num0 でパネル表示。")
   :model.noNumpadMode
   ?Tr(L"無小鍵盤模式已啟用：非建築模式時，主鍵盤 0 開啟／關閉 EAI 面板，主鍵盤 1～9 轉為 EAI 快捷鍵（進入建築模式自動還原）。",
       L"No-Numpad Mode enabled: outside Building Mode, top-row 0 toggles the EAI panel and 1–9 trigger EAI shortcuts (restored in Building Mode).",
       L"テンキーレスモード有効：建築モード以外では上段 0 で EAI パネルを開閉し、上段 1～9 が EAI ショートカットになります（建築モード時は自動復帰）。")
   :Tr(L"啟動遊戲後自動連接，進入可操作場景按 Num0 開啟催眠互動介面。",
       L"Auto-connects in game. Press Num0 in a playable scene to open HypnoEndfield.",
       L"ゲーム内で自動接続します。操作可能シーンで Num0 を押すと催眠メニューが開きます。");
  if(model.vrMode&&model.noNumpadMode){
   hint+=Tr(L"\n無小鍵盤模式已啟用：非建築模式時主鍵盤 0～9 轉為 EAI 快捷鍵。",
            L"\nNo-Numpad Mode enabled: outside Building Mode, top-row 0–9 act as EAI shortcuts.",
            L"\nテンキーレスモード有効：建築モード以外は上段 0～9 が EAI ショートカットになります。");
  }
  Text(dc,hint,252,272,width-290,62,regular,(model.vrMode||model.noNumpadMode)?Accent:Muted);
  Text(dc,std::wstring(Tr(L"外型 Mod  ·  ",L"Appearance Mods  ·  ",L"外見 Mod  ·  "))+std::to_wstring(modCount)+Tr(L" 個 INI 檔案",L" INI files",L" 件の INI ファイル"),252,340,width-290,32,regular,Muted);
  const int logTop=std::max(390,height-225);
  RECT logRect{Scale(252),Scale(logTop),rect.right-Scale(28),rect.bottom-Scale(28)};
  FillRect(dc,&logRect,panel);
  Text(dc,Tr(L"啟動與宿主日誌",L"Launch and Host Logs",L"起動ログとホストログ"),268,logTop+14,width-310,24,regular,Muted);
  EndPaint(window,&ps);
 }
 void RefreshLog(){
  std::wstring combined=messages.empty()?Tr(L"選擇遊戲後，按「啟動遊戲」。",L"Select the game, then click Launch Game.",L"ゲームを選択して「ゲームを起動」を押してください。"):messages;
  try{
   static const auto directory=StandaloneFolder(LocalData(),EAI_VERSION_W,PackageRoot());
   for(auto name:{L"launch.log",L"host.log"}){
   const auto file=directory/name;
   if(fs::is_regular_file(file)){
    std::ifstream input(file,std::ios::binary);
    const auto size=fs::file_size(file);
    if(size>32768)input.seekg(static_cast<std::streamoff>(size-32768));
    std::string text{std::istreambuf_iterator<char>(input),{}};
    if(size>32768){auto newline=text.find('\n');if(newline!=text.npos)text.erase(0,newline+1);}
    combined+=L"\r\n\r\n"+std::wstring(name)+L"\r\n"+Wide(text.c_str());
   }
   }
   if(status==Status::LaunchFailed&&!messages.empty()){
    combined+=L"\r\n\r\n["+std::wstring(Tr(L"錯誤",L"Error",L"エラー"))+L"] "+messages;
   }
  }catch(const std::exception&){}
  if(combined!=hostLog){hostLog=std::move(combined);SetWindowTextW(log,hostLog.c_str());SendMessageW(log,EM_SETSEL,hostLog.size(),hostLog.size());SendMessageW(log,EM_SCROLLCARET,0,0);}
 }
 void Command(HWND window,int id){
  if(id==Language){
   const auto selected=static_cast<Locale>(SendMessageW(language,CB_GETCURSEL,0,0));
   if(!UiLanguagePreference::Save(model.languagePath,selected)){
    SendMessageW(language,CB_SETCURSEL,int(model.locale),0);
    throw std::runtime_error(model.locale==Locale::Japanese?"言語設定を保存できません。":model.locale==Locale::English?"Could not save the language preference.":"無法保存語言設定。");
   }
   model.locale=selected;
   if(status==Status::Ready)messages.clear();
   Localize(window);
   return;
  }
  if(model.launch.valid()||model.updateDownload||model.updateLogin)return;
  if(id==CheckUpdate){
   if(model.updateCheck)return;
   if(model.hasUpdate){PromptAndRunUpdate(window);return;}
   StartUpdateCheck(window,true);
   return;
  }
  if(id==OpenGuide){ShowGuide(window);return;}
  if(id==VrModeToggle){
   model.vrMode=!model.vrMode;
   if(IsGame(model.game))SaveLauncherSettings(model.settings,model.game,model.guideSeen,model.vrMode,model.noNumpadMode);
   Localize(window);
   messages=model.vrMode
    ?Tr(L"已切換為 VR 模式啟動（OpenXR）。",L"Switched to VR Mode launch (OpenXR).",L"VR モード起動（OpenXR）に切り替えました。")
    :Tr(L"已切換為一般模式啟動。",L"Switched to standard launch mode.",L"通常モード起動に切り替えました。");
   RefreshLog();InvalidateRect(window,nullptr,FALSE);return;
  }
  if(id==NoNumpadToggle){
   model.noNumpadMode=!model.noNumpadMode;
   if(IsGame(model.game))SaveLauncherSettings(model.settings,model.game,model.guideSeen,model.vrMode,model.noNumpadMode);
   Localize(window);
   messages=model.noNumpadMode
    ?Tr(L"已啟用無小鍵盤模式：非建築模式時將停用主鍵盤 0～9 遊戲原功能並轉為 EAI 快捷鍵。",
        L"No-Numpad Mode enabled: outside Building Mode, top-row 0–9 are blocked from the game and remapped to EAI shortcuts.",
        L"テンキーレスモードを有効にしました：建築モード以外は上段 0～9 のゲーム入力を無効化し EAI ショートカットに割り当てます。")
    :Tr(L"已關閉無小鍵盤模式：恢復主鍵盤 0～9 遊戲原功能。",
        L"No-Numpad Mode disabled: top-row 0–9 restored to game controls.",
        L"テンキーレスモードを無効にしました：上段 0～9 を通常のゲーム操作に戻します。");
   RefreshLog();InvalidateRect(window,nullptr,FALSE);return;
  }
  if(id==Browse){
   auto selected=BrowseGame(window,model.game,model.locale);
   if(!selected.empty()){
    if(!IsGame(selected))throw std::runtime_error(model.locale==Locale::Japanese?"ゲームフォルダー内の Endfield.exe を選択してください。":model.locale==Locale::English?"Select Endfield.exe from the game folder.":"請選擇遊戲目錄中的 Endfield.exe。");
    SaveLauncherSettings(model.settings,selected,model.guideSeen,model.vrMode,model.noNumpadMode);model.game=selected;SetWindowTextW(path,selected.c_str());
    messages=Tr(L"已儲存遊戲路徑。",L"Game path saved.",L"ゲームのパスを保存しました。");status=Status::Ready;
   }
  }else if(id==Launch){
   if(!IsGame(model.game))throw std::runtime_error(model.locale==Locale::Japanese?"有効な Endfield.exe を選択してください。":model.locale==Locale::English?"Select a valid Endfield.exe first.":"請先選擇有效的 Endfield.exe。");
   const auto selected=model.game,parent=model.game==model.emlGame?model.official:fs::path{};
   const bool vrMode=model.vrMode,noNumpadMode=model.noNumpadMode;
   model.launch=std::async(std::launch::async,[window,selected,parent,vrMode,noNumpadMode]{return RunStandalone(window,selected,parent,false,vrMode,noNumpadMode);});
   EnableWindow(launchButton,FALSE);EnableWindow(vrModeButton,FALSE);EnableWindow(noNumpadButton,FALSE);EnableWindow(browseButton,FALSE);EnableWindow(updateButton,FALSE);
   status=Status::Launching;messages=vrMode
    ?Tr(L"正在以 VR 模式啟動遊戲與 EAI 宿主…",L"Starting the game and EAI host in VR Mode…",L"VR モードでゲームと EAI ホストを起動中…")
    :Tr(L"正在啟動遊戲與 EAI 宿主…",L"Starting the game and EAI host…",L"ゲームと EAI ホストを起動中…");
  }else if(id==OpenMods){
   const auto folder=AppearanceMods::Prepare(PackageRoot());
   if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
    throw std::runtime_error("Windows 無法開啟 mod 資料夾。");
  }else if(id==OpenData||id==OpenLog){
   auto directory=EaiPaths::AppDataDir(LocalData());
   if(id==OpenLog)directory=StandaloneFolder(LocalData(),EAI_VERSION_W,PackageRoot());
   fs::create_directories(directory);
   if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",directory.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
    throw std::runtime_error("Windows 無法開啟資料夾。");
  }
  RefreshLog();InvalidateRect(window,nullptr,FALSE);
 }
 void Tick(HWND window){
  if(std::chrono::steady_clock::now()-lastModScan>std::chrono::seconds(2)){
   lastModScan=std::chrono::steady_clock::now();
   if(auto languageChoice=UiLanguagePreference::Load(model.languagePath);languageChoice&&*languageChoice!=model.locale){
    model.locale=*languageChoice;
    SendMessageW(language,CB_SETCURSEL,int(model.locale),0);
    if(status==Status::Ready)messages.clear();
    Localize(window);
   }
   const auto count=AppearanceMods::Count(PackageRoot()/L"mod");
   if(count!=modCount){modCount=count;InvalidateRect(window,nullptr,FALSE);}
  }
  if(model.launch.valid()&&model.launch.wait_for(std::chrono::seconds(0))==std::future_status::ready){
   try{
    auto result=model.launch.get();status=Status::Loaded;
    messages=std::wstring(Tr(L"遊戲已啟動，EAI 宿主已載入。PID ",L"Game started and EAI host loaded. PID ",L"ゲームが起動し、EAI ホストを読み込みました。PID "))+std::to_wstring(result.at("process_id").get<unsigned>());
   }catch(const std::exception& error){
    status=Status::LaunchFailed;
    messages=Wide(error.what());
    MessageBoxW(window,messages.c_str(),Tr(L"啟動失敗",L"Launch Failed",L"起動失敗"),MB_OK|MB_ICONERROR);
   }
   EnableWindow(launchButton,TRUE);EnableWindow(vrModeButton,TRUE);EnableWindow(noNumpadButton,TRUE);EnableWindow(browseButton,TRUE);EnableWindow(updateButton,TRUE);InvalidateRect(window,nullptr,FALSE);
  }
  if(model.updateLogin&&model.updateLogin->done.load(std::memory_order_acquire)){
   auto res=std::move(model.updateLogin);
   RefreshUpdateButton();
   if(res->status==EaiUpdater::AuthHttpStatus::Ok){
    EaiUpdater::SaveSessionCookie(model.sessionPath,res->sessionCookie);
    EaiUpdater::WipeString(res->sessionCookie);
    messages=Tr(L"登入成功，正在檢查最新版本…",L"Signed in. Checking for the latest version…",L"ログインに成功しました。最新バージョンを確認中…");
    RefreshLog();
    StartUpdateCheck(window,true,res->resumeDownload);
   }else if(res->status==EaiUpdater::AuthHttpStatus::Unauthorized){
    messages=Tr(L"存取密碼錯誤，請重新輸入最新密碼。",L"Incorrect access password. Please try again.",L"アクセスパスワードが正しくありません。最新のパスワードを再入力してください。");
    RefreshLog();
    RequestPasswordAndLogin(window,res->manual,res->resumeDownload,
     Tr(L"請輸入最新存取密碼以檢查與下載更新：",
        L"Please enter the latest access password to check for updates:",
        L"アップデートを確認するには最新のアクセスパスワードを入力してください："),
     Tr(L"密碼錯誤（HTTP 401），請確認最新存取密碼後重試。",
        L"Incorrect password (HTTP 401). Please verify and try again.",
        L"パスワードが間違っています（HTTP 401）。確認して再入力してください。"));
   }else{
    messages=std::wstring(Tr(L"登入更新站失敗：",L"Sign-in failed: ",L"ログインに失敗しました："))+Wide(res->error.c_str());
    RefreshLog();
    const std::wstring errMsg=std::wstring(Tr(L"無法登入更新站：\n",L"Could not sign in to the update site:\n",L"更新サイトにログインできませんでした：\n"))+
     Wide(res->error.c_str())+
     Tr(L"\n\n是否改以瀏覽器開啟下載站？",L"\n\nOpen the download site in your browser instead?",L"\n\nブラウザでダウンロードサイトを開きますか？");
    if(MessageBoxW(window,errMsg.c_str(),Tr(L"登入失敗",L"Sign-In Failed",L"ログイン失敗"),MB_YESNO|MB_ICONWARNING)==IDYES){
     OpenReleasePage(window,{});
    }
   }
  }
  if(model.updateCheck&&model.updateCheck->done.load(std::memory_order_acquire)){
   auto res=std::move(model.updateCheck);
   if(res->status==EaiUpdater::AuthHttpStatus::Ok){
    if(res->hasUpdate){
     model.hasUpdate=true;
     model.latestRelease=res->release;
     const auto verW=Wide(res->release.version.c_str());
     messages=std::wstring(Tr(L"發現新版本 v",L"New version available: v",L"新しいバージョンがあります：v"))+verW+
              Tr(L"！點擊左側按鈕即可一鍵自動更新。",L". Click the left Update button to install automatically.",L"。左側のボタンから自動更新できます。");
     RefreshUpdateButton();
     RefreshLog();
     InvalidateRect(window,nullptr,FALSE);
     if(!model.launch.valid()){
      if(res->autoDownloadIfNewer)StartUpdateDownload(window);
      else PromptAndRunUpdate(window);
     }
    }else{
     model.hasUpdate=false;
     RefreshUpdateButton();
     if(res->manual){
      messages=Tr(L"目前已是最新版本（v" EAI_VERSION_W L"）。",L"You are already on the latest version (v" EAI_VERSION_W L").",L"すでに最新バージョンです（v" EAI_VERSION_W L"）。");
      RefreshLog();
      MessageBoxW(window,messages.c_str(),Tr(L"檢查更新",L"Check for Updates",L"アップデート確認"),MB_OK|MB_ICONINFORMATION);
     }
    }
   }else if(res->status==EaiUpdater::AuthHttpStatus::Unauthorized){
    EaiUpdater::ClearSessionCookie(model.sessionPath);
    RefreshUpdateButton();
    messages=Tr(L"更新站存取憑證已過期（可能已發布新版並輪換密碼），請輸入最新存取密碼。",
                L"Update session expired (a new release may have rotated the password). Please enter the latest access password.",
                L"更新サイトのセッションが期限切れです（新バージョン公開によりパスワードが変更された可能性があります）。最新のアクセスパスワードを入力してください。");
    RefreshLog();
    if(!model.launch.valid()){
     RequestPasswordAndLogin(window,res->manual,res->autoDownloadIfNewer,
      res->manual
       ?Tr(L"存取憑證已過期或密碼已更新，請輸入最新存取密碼：",
           L"Your session expired or the password was rotated. Enter the latest access password:",
           L"セッションが期限切れ、またはパスワードが変更されました。最新のアクセスパスワードを入力してください：")
       :Tr(L"存取憑證已過期（可能已有新版本並更換密碼），請輸入最新存取密碼以檢查更新：",
           L"Your session expired (a new version may have rotated the password). Enter the latest access password to check for updates:",
           L"セッションが期限切れです（新バージョンでパスワードが変更された可能性があります）。最新のアクセスパスワードを入力してください："),
      L"");
    }
   }else{
    RefreshUpdateButton();
    if(res->manual){
     messages=std::wstring(Tr(L"檢查更新失敗：",L"Update check failed: ",L"アップデート確認に失敗しました："))+Wide(res->error.c_str());
     RefreshLog();
     const std::wstring errMsg=std::wstring(Tr(L"檢查更新失敗：\n",L"Failed to check for updates:\n",L"アップデートの確認に失敗しました：\n"))+
      Wide(res->error.c_str())+
      Tr(L"\n\n是否開啟下載站頁面手動查看？",L"\n\nOpen the download site in your browser?",L"\n\nダウンロードサイトをブラウザで開きますか？");
     if(MessageBoxW(window,errMsg.c_str(),Tr(L"檢查更新失敗",L"Update Check Failed",L"アップデート確認失敗"),MB_YESNO|MB_ICONWARNING)==IDYES){
      OpenReleasePage(window,{});
     }
    }
   }
  }
  if(model.updateDownload){
   if(!model.updateDownload->done.load(std::memory_order_acquire)){
    const int pct=model.updateDownload->progress.load(std::memory_order_relaxed);
    if(pct!=lastDownloadPct){
     lastDownloadPct=pct;
     RefreshUpdateButton();
    }
   }else{
    auto res=std::move(model.updateDownload);
    lastDownloadPct=-1;
    if(!res->ok){
     EnableWindow(launchButton,TRUE);EnableWindow(vrModeButton,TRUE);EnableWindow(noNumpadButton,TRUE);EnableWindow(browseButton,TRUE);EnableWindow(updateButton,TRUE);
     RefreshUpdateButton();
     if(res->status==EaiUpdater::AuthHttpStatus::Unauthorized){
      EaiUpdater::ClearSessionCookie(model.sessionPath);
      messages=Tr(L"下載時存取憑證已過期，請重新輸入最新存取密碼。",L"Download session expired. Please enter the latest access password.",L"ダウンロード中にセッションが期限切れになりました。最新のアクセスパスワードを再入力してください。");
      RefreshLog();
      RequestPasswordAndLogin(window,true,true,
       Tr(L"存取憑證已過期或密碼已更新，請輸入最新存取密碼以繼續下載：",
          L"Your session expired or the password was rotated. Enter the latest access password to resume downloading:",
          L"セッションが期限切れ、またはパスワードが変更されました。最新のアクセスパスワードを入力してダウンロードを再開してください："),
       L"");
     }else{
      status=Status::Error;
      messages=std::wstring(Tr(L"下載更新失敗：",L"Update download failed: ",L"アップデートのダウンロードに失敗しました："))+Wide(res->error.c_str());
      RefreshLog();
      const std::wstring errMsg=std::wstring(Tr(L"自動下載更新失敗：\n",L"Failed to download the update:\n",L"自動ダウンロードに失敗しました：\n"))+
       Wide(res->error.c_str())+
       Tr(L"\n\n是否開啟下載站手動下載？",L"\n\nOpen the download site to download manually?",L"\n\nダウンロードサイトを開いて手動ダウンロードしますか？");
      if(MessageBoxW(window,errMsg.c_str(),Tr(L"下載失敗",L"Download Failed",L"ダウンロード失敗"),MB_YESNO|MB_ICONWARNING)==IDYES){
       OpenReleasePage(window,res->htmlUrl);
      }
     }
    }else if(EaiUpdater::IsProcessRunning(L"Endfield.exe")){
     EnableWindow(launchButton,TRUE);EnableWindow(vrModeButton,TRUE);EnableWindow(noNumpadButton,TRUE);EnableWindow(browseButton,TRUE);EnableWindow(updateButton,TRUE);
     RefreshUpdateButton();
     MessageBoxW(window,
      Tr(L"偵測到遊戲（Endfield.exe）仍在執行中，請先關閉遊戲後再點擊更新按鈕。",
         L"Endfield.exe is running. Close the game first, then click Update again.",
         L"ゲーム（Endfield.exe）が実行中です。終了してから再度更新ボタンを押してください。"),
      Tr(L"無法套用更新",L"Cannot Apply Update",L"更新を適用できません"),MB_OK|MB_ICONWARNING);
    }else{
     const auto stagedExe=res->stagedRoot/L"EAI.Launcher.exe";
     const auto targetRoot=PackageRoot();
     const std::wstring args=L"--apply-update "+std::to_wstring(GetCurrentProcessId())+L" "+
      EaiUpdater::QuoteCmdArg(res->stagedRoot.wstring())+L" "+
      EaiUpdater::QuoteCmdArg(targetRoot.wstring())+L" "+
      EaiUpdater::QuoteCmdArg(Wide(res->version.c_str()));
     if(LaunchDetachedProcess(stagedExe,args,res->stagedRoot)){
      DestroyWindow(window);
      return;
     }
     EnableWindow(launchButton,TRUE);EnableWindow(vrModeButton,TRUE);EnableWindow(noNumpadButton,TRUE);EnableWindow(browseButton,TRUE);EnableWindow(updateButton,TRUE);
     RefreshUpdateButton();
     status=Status::Error;
     messages=Tr(L"無法啟動更新程序，請從下載站手動下載。",L"Could not start the updater process. Please download manually from the download site.",L"更新プロセスを起動できませんでした。ダウンロードサイトから手動でダウンロードしてください。");
     RefreshLog();
     const std::wstring errMsg=messages+Tr(L"\n\n是否開啟下載站頁面？",L"\n\nOpen the download site?",L"\n\nダウンロードサイトを開きますか？");
     if(MessageBoxW(window,errMsg.c_str(),Tr(L"更新失敗",L"Update Failed",L"更新失敗"),MB_YESNO|MB_ICONERROR)==IDYES){
      OpenReleasePage(window,res->htmlUrl);
     }
    }
   }
  }
  RefreshLog();
 }
};

LRESULT CALLBACK LauncherProc(HWND window,UINT message,WPARAM wparam,LPARAM lparam){
 auto state=reinterpret_cast<LauncherWindow*>(GetWindowLongPtrW(window,GWLP_USERDATA));
 if(message==WM_NCCREATE){
  state=static_cast<LauncherWindow*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
  SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(state));
 }
 if(!state)return DefWindowProcW(window,message,wparam,lparam);
 try{
  switch(message){
   case WM_CREATE:
    state->path=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",state->model.game.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_READONLY|ES_AUTOHSCROLL,0,0,0,0,window,nullptr,nullptr,nullptr);
    state->browseButton=state->Button(window,L"選擇遊戲…",Browse);
    state->launchButton=state->Button(window,L"啟動遊戲",Launch);
    state->vrModeButton=state->Button(window,L"☐ VR 模式（OpenXR）",VrModeToggle);
    state->noNumpadButton=state->Button(window,L"☐ 無小鍵盤模式",NoNumpadToggle);
    state->Button(window,L"開啟資料目錄",OpenData);state->Button(window,L"開啟日誌目錄",OpenLog);
    state->Button(window,L"開啟 mod 資料夾",OpenMods);
    state->Button(window,L"外型安裝指南",OpenGuide);
    state->language=CreateWindowW(L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST,0,0,0,0,
                                 window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(Language)),nullptr,nullptr);
    SendMessageW(state->language,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"繁體中文"));
    SendMessageW(state->language,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"English"));
    SendMessageW(state->language,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"日本語"));
    SendMessageW(state->language,CB_SETCURSEL,int(state->model.locale),0);
    state->updateButton=state->Button(window,L"檢查更新",CheckUpdate);
    AppearanceMods::Prepare(PackageRoot());
    state->log=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|ES_READONLY|ES_MULTILINE|ES_AUTOVSCROLL,0,0,0,0,window,nullptr,nullptr,nullptr);
    state->Fonts(window);state->Layout(window);state->Localize(window);SetTimer(window,1,300,nullptr);return 0;
   case WM_SIZE:state->Layout(window);return 0;
   case WM_DPICHANGED:{
    auto r=reinterpret_cast<RECT*>(lparam);state->Fonts(window);
    SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);return 0;
   }
   case WM_GETMINMAXINFO:{
    auto info=reinterpret_cast<MINMAXINFO*>(lparam);
    info->ptMinTrackSize={state->Scale(850),state->Scale(650)};return 0;
   }
   case WM_PAINT:state->Paint(window);return 0;
   case WM_ERASEBKGND:return 1;
   case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{
    auto dc=reinterpret_cast<HDC>(wparam);SetTextColor(dc,Foreground);SetBkColor(dc,Panel);return reinterpret_cast<LRESULT>(state->panel);
   }
   case WM_DRAWITEM:{
    const auto item=reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
    bool primary=item->CtlID==Launch,vrActive=(item->CtlID==VrModeToggle&&state->model.vrMode)||(item->CtlID==NoNumpadToggle&&state->model.noNumpadMode)||(item->CtlID==CheckUpdate&&state->model.hasUpdate),disabled=(item->itemState&ODS_DISABLED)!=0;
    COLORREF color=disabled?RGB(40,46,54):primary?Accent:vrActive?VrAccent:RGB(43,55,70);
    if((item->itemState&ODS_SELECTED)&&!disabled)color=primary?RGB(227,145,77):vrActive?RGB(36,112,120):RGB(60,75,91);
    auto brush=CreateSolidBrush(color);FillRect(item->hDC,&item->rcItem,brush);DeleteObject(brush);
    wchar_t text[128]{};GetWindowTextW(item->hwndItem,text,128);
    SelectObject(item->hDC,state->regular);SetBkMode(item->hDC,TRANSPARENT);
    SetTextColor(item->hDC,disabled?Muted:primary?Background:Foreground);
    RECT rect=item->rcItem;DrawTextW(item->hDC,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    if(item->itemState&ODS_FOCUS){InflateRect(&rect,-4,-4);DrawFocusRect(item->hDC,&rect);}return TRUE;
   }
   case WM_COMMAND:
    if(HIWORD(wparam)==BN_CLICKED||(LOWORD(wparam)==Language&&HIWORD(wparam)==CBN_SELCHANGE))
     state->Command(window,LOWORD(wparam));
    return 0;
   case WM_APP+1:if(!state->model.guideSeen)state->ShowGuide(window);return 0;
   case WM_APP+2:state->StartUpdateCheck(window,false);return 0;
   case WM_TIMER:state->Tick(window);return 0;
   case WM_CLOSE:
    if(state->model.launch.valid()){state->messages=state->Tr(L"啟動進行中，請等待載入結果。",L"Wait for the game launch to finish.",L"ゲームの起動が完了するまでお待ちください。");state->RefreshLog();return 0;}
    if(state->model.updateDownload||state->model.updateLogin){state->messages=state->Tr(L"更新進行中，請稍候。",L"Wait for the update operation to finish.",L"アップデート処理が完了するまでお待ちください。");state->RefreshLog();return 0;}
    DestroyWindow(window);return 0;
   case WM_DESTROY:KillTimer(window,1);PostQuitMessage(0);return 0;
  }
 }catch(const std::exception& error){
  state->status=LauncherWindow::Status::Error;state->messages=Wide(error.what());state->RefreshLog();InvalidateRect(window,nullptr,FALSE);
 }
 return DefWindowProcW(window,message,wparam,lparam);
}

int ShowLauncher(HINSTANCE instance,Launcher& launcher){
 LauncherWindow state(launcher);
 WNDCLASSW wc{};wc.lpfnWndProc=LauncherProc;wc.hInstance=instance;wc.lpszClassName=L"HypnoEndfield.Standalone.Launcher";
 wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));wc.hIcon=LoadIconW(nullptr,MAKEINTRESOURCEW(32512));
 if(!RegisterClassW(&wc))throw std::runtime_error("無法註冊啟動器視窗。");
 auto window=CreateWindowW(wc.lpszClassName,L"HypnoEndfield  " EAI_VERSION_W,
                          WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1100,760,nullptr,nullptr,instance,&state);
 if(!window)throw std::runtime_error("無法建立啟動器視窗。");
 ShowWindow(window,SW_SHOW);UpdateWindow(window);
 if(!launcher.guideSeen)PostMessageW(window,WM_APP+1,0,0);
 if(launcher.updatedNotice.empty())PostMessageW(window,WM_APP+2,0,0);
 MSG message{};
 while(GetMessageW(&message,nullptr,0,0)>0){
  if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}
 }
 return static_cast<int>(message.wParam);
}
