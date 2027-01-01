#ifndef RuntimeRoot
#define RuntimeRoot ".build\PluginDemo"
#endif
#ifndef SwitcherDigest
#define SwitcherDigest ""
#endif
[Setup]
#ifdef Smoke
AppId=AeroPanel.Setup.Sandbox
PrivilegesRequired=lowest
DefaultDirName={localappdata}\AeroPanel.Setup.Sandbox
#else
AppId=AeroPanel.Monitor
PrivilegesRequired=admin
DefaultDirName={autopf}\AeroPanel
ArchitecturesInstallIn64BitMode=x64compatible
#endif
ArchitecturesAllowed=x64compatible
AppName=AeroPanel
AppVersion={#Tag}
AppPublisher=Drinkwater10086
AppPublisherURL=https://github.com/Drinkwater10086/aeropanel
UninstallDisplayIcon={app}\AeroPanel.exe
DefaultGroupName=AeroPanel
SetupIconFile=assets\AeroPanel.ico
WizardStyle=classic
DisableWelcomePage=no
DisableDirPage=auto
AllowNoIcons=yes
DisableProgramGroupPage=yes
DisableReadyPage=no
DisableFinishedPage=no
UsePreviousAppDir=yes
UsePreviousTasks=yes
SetupMutex=AeroPanel.Install.Lock
CloseApplications=no
RestartApplications=no
OutputDir=.build
OutputBaseFilename={#Output}
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "zhcn"; MessagesFile: ".build\ChineseSimplified.isl"

[Tasks]
Name: "startup"; Description: "登录 Windows 后自动启动 AeroPanel"; Flags: unchecked
Name: "desktop"; Description: "创建桌面快捷方式"; Flags: unchecked
Name: "switcher"; Description: "安装分辨率与刷新率自动切换插件 AeroResolutionSwitcher"; Flags: unchecked; Check: NeedsChoice

[Files]
Source: ".build\AeroPanel.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: ".build\release-channel.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "Start-AeroPanel.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "Start-InstalledAeroPanel.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "Check-Environment.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "PresentMon-LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "src\NVIDIA-DRS.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "{#RuntimeRoot}\licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "{#RuntimeRoot}\runtime\board-voltage\BoardVoltage.exe"; DestDir: "{app}\runtime\board-voltage"; Flags: ignoreversion
Source: "{#RuntimeRoot}\runtime\board-voltage\*MonoPosixHelper.dll"; DestDir: "{app}\runtime\board-voltage"; Flags: ignoreversion
Source: ".build\Plugins\AeroResolutionSwitcher.dll"; DestDir: "{app}\Plugins"; Flags: ignoreversion onlyifdoesntexist; Check: InstallSwitcher
Source: ".build\Plugins\plugin.json"; DestDir: "{app}\Plugins"; Flags: ignoreversion onlyifdoesntexist; Check: InstallSwitcherManifest
Source: ".build\Plugins\AeroProcessManager.exe"; DestDir: "{app}\Plugins"; Flags: ignoreversion; Check: HasProcessManager
Source: ".build\AeroProcessManager-v1.1.2\plugin.json"; DestDir: "{app}\Plugins"; DestName: "AeroProcessManager.json"; Flags: ignoreversion; Check: HasProcessManager


#ifndef Smoke
[Icons]
Name: "{group}\AeroPanel"; Filename: "{app}\AeroPanel.exe"
Name: "{autodesktop}\AeroPanel"; Filename: "{app}\AeroPanel.exe"; Tasks: desktop

[Run]
Filename: "{app}\AeroPanel.exe"; Description: "启动 AeroPanel"; Flags: postinstall nowait skipifsilent runascurrentuser
Filename: "{app}\AeroPanel.exe"; Flags: nowait runascurrentuser; Check: AutoLaunch

[UninstallRun]
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\Start-InstalledAeroPanel.ps1"" -Disable"; Flags: runhidden waituntilterminated; RunOnceId: RemoveStartup
#endif

[UninstallDelete]
Type: files; Name: "{app}\Plugins\AeroResolutionSwitcher.dll"
Type: files; Name: "{app}\Plugins\plugin.json"
Type: files; Name: "{app}\runtime\ApiProbe.exe"
Type: files; Name: "{app}\runtime\PresentMon.exe"
Type: files; Name: "{app}\runtime\PresentMonLatency.exe"
Type: files; Name: "{app}\Plugins\AeroFrame.dll"
Type: files; Name: "{app}\Plugins\AeroFrame.json"
Type: files; Name: "{app}\Plugins\AeroSystemOptimize.dll"
Type: files; Name: "{app}\Plugins\AeroSystemOptimize.json"
Type: files; Name: "{app}\Plugins\AeroFrameLimiter.dll"
Type: files; Name: "{app}\Plugins\AeroFrameLimiter.json"
Type: files; Name: "{app}\Plugins\AeroProcessManager.exe"
Type: files; Name: "{app}\Plugins\AeroProcessManager.json"
Type: dirifempty; Name: "{app}\Plugins"
Type: dirifempty; Name: "{app}\runtime"

[Code]
function HasProcessManager: Boolean;
begin
 Result := FileExists(ExpandConstant('{app}\Plugins\AeroProcessManager.exe'));
end;

var
  Previous, Portable: String;
  Migrate, StartupInitialized, InstallSwitcherSelected, RepairSwitcherManifest: Boolean;

function StartupActive: Boolean;
var
  Service, Root, Task: Variant;
begin
#ifdef Smoke
  Result := FileExists(ExpandConstant('{app}\startup.test'));
#else
  Result := FileExists(ExpandConstant('{userstartup}\AeroPanel.lnk'));
  try
    Service := CreateOleObject('Schedule.Service');
    Service.Connect();
    Root := Service.GetFolder('\');
    Task := Root.GetTask('AeroPanel Startup');
    if Task.Enabled then Result := True;
  except
    Log('No existing AeroPanel task found.');
  end;
#endif
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpSelectTasks) and not StartupInitialized and not WizardSilent then begin
    StartupInitialized := True;
    if StartupActive then WizardSelectTasks('startup') else WizardSelectTasks('!startup');
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Option: String;
  Code: Integer;
begin
  if CurStep <> ssPostInstall then Exit;
  { The application updater must preserve later changes made in Settings. }
  if ExpandConstant('{param:RELAUNCH|0}') = '1' then Exit;
#ifdef Smoke
  if WizardIsTaskSelected('startup') then
    SaveStringToFile(ExpandConstant('{app}\startup.test'),'enabled',False)
  else DeleteFile(ExpandConstant('{app}\startup.test'));
#else
  if WizardIsTaskSelected('startup') then Option := '-Enable' else Option := '-Disable';
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{app}\Start-InstalledAeroPanel.ps1') + '" ' + Option,
      ExpandConstant('{app}'),SW_HIDE,ewWaitUntilTerminated,Code) or (Code <> 0) then begin
    Log('AeroPanel startup change failed, code '+IntToStr(Code));
    SuppressibleMsgBox('无法更改开机自启。请在 AeroPanel 设置中重试。',mbError,MB_OK,IDOK);
  end;
#endif
end;

function NeedsChoice: Boolean;
begin
  Result := not FileExists(ExpandConstant('{app}\Plugins\AeroResolutionSwitcher.dll')) and
    ((Previous <> '') or not FileExists(ExpandConstant('{app}\AeroPanel.ini.rules')));
end;

function InstallSwitcher: Boolean;
begin
  Result := InstallSwitcherSelected;
end;

function InstallSwitcherManifest: Boolean;
begin
  Result := InstallSwitcherSelected or RepairSwitcherManifest;
end;

function AutoLaunch: Boolean;
begin
  Result := WizardSilent and (ExpandConstant('{param:RELAUNCH|0}') = '1');
end;

procedure InitializeWizard;
var
  Items, Item: Variant;
begin
#ifdef Smoke
  RegQueryStringValue(HKCU,'Software\Microsoft\Windows\CurrentVersion\Uninstall\AeroPanel.Setup.Sandbox_is1','InstallLocation',Previous);
#else
  RegQueryStringValue(HKLM64,'Software\Microsoft\Windows\CurrentVersion\Uninstall\AeroPanel.Monitor_is1','InstallLocation',Previous);
  try
    Item := CreateOleObject('WbemScripting.SWbemLocator'); Items := Item.ConnectServer('.', 'root\cimv2'); Items := Items.ExecQuery('SELECT ExecutablePath FROM Win32_Process WHERE Name="AeroPanel.exe"');
    if Items.Count = 1 then begin
      Item := Items.ItemIndex(0);
      if not VarIsNull(Item.ExecutablePath) then begin
        Portable := ExtractFileDir(Item.ExecutablePath);
        if not FileExists(Portable+'\Start-AeroPanel.ps1') then Portable := '';
      end;
    end;
  except
  end;
#endif
  if (Previous = '') and (Portable = '') then begin
#ifndef Smoke
    try
      Item := CreateOleObject('Schedule.Service');
      Item.Connect();
      Items := Item.GetFolder('\');
      Item := Items.GetTask('AeroPanel Startup');
      Items := Item.Definition;
      Item := Items.Actions;
      Items := Item.Item(1);
      Portable := Items.WorkingDirectory;
      if not FileExists(Portable+'\AeroPanel.exe') or not FileExists(Portable+'\Start-InstalledAeroPanel.ps1') then Portable := '';
    except
      Portable := '';
    end;
#endif
  end;
  if Previous <> '' then WizardForm.DirEdit.Text := RemoveBackslashUnlessRoot(Previous)
  else if Portable <> '' then WizardForm.DirEdit.Text := Portable;
end;

function StopPanel: Boolean;
var
  I: Integer;
  W: HWND;
begin
  Result := True;
#ifndef Smoke
  W := FindWindowByClassName('AeroPanelStandalone');
  if W <> 0 then PostMessage(W, $0010, 0, 0);
  for I := 1 to 100 do begin
    if not CheckForMutexes('Local\AeroPanel.Standalone.v1') then Exit;
    Sleep(100);
  end;
  Result := False;
#endif
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Dir: String;
begin
  Dir := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  if ((Previous <> '') and (CompareText(Dir,RemoveBackslashUnlessRoot(Previous)) <> 0)) or
     ((Portable <> '') and (CompareText(Dir,Portable) <> 0)) then begin
    Result := '检测到已有 AeroPanel，请在原目录升级，避免重复安装。';
    Exit;
  end;
  if (Previous = '') and (Portable = '') and FileExists(Dir+'\AeroPanel.exe') and
     not FileExists(Dir+'\Start-AeroPanel.ps1') then begin
    Result := '此目录已有无法确认来源的同名程序，请选择空目录。';
    Exit;
  end;
  Migrate := (Previous = '') and FileExists(Dir+'\AeroPanel.ini.rules');
  { Freeze the decision before copying the DLL; otherwise NeedsChoice becomes false before the manifest is copied. }
  InstallSwitcherSelected := (Migrate or ((ExpandConstant('{param:RELAUNCH|0}') <> '1') and NeedsChoice and WizardIsTaskSelected('switcher'))) and not FileExists(Dir+'\Plugins\AeroResolutionSwitcher.dll');
  RepairSwitcherManifest := False;
  if ('{#SwitcherDigest}' <> '') and FileExists(Dir+'\Plugins\AeroResolutionSwitcher.dll') and not FileExists(Dir+'\Plugins\plugin.json') then begin
    try
      RepairSwitcherManifest := CompareText(GetSHA256OfFile(Dir+'\Plugins\AeroResolutionSwitcher.dll'),'{#SwitcherDigest}') = 0;
    except
      Log('Could not verify existing switcher DLL; preserving it without changing its manifest.');
    end;
  end;
  if FileExists(Dir+'\display-recovery.bin') then begin
    Result := '游戏显示模式尚未恢复。请先退出游戏并恢复桌面分辨率，再继续安装。';
    Exit;
  end;
  if not StopPanel then Result := '请先退出正在运行的 AeroPanel。'
  else if FileExists(Dir+'\display-recovery.bin') then Result := '请先恢复桌面分辨率。';
end;

function InitializeUninstall: Boolean;
begin
  Result := not FileExists(ExpandConstant('{app}\display-recovery.bin'));
  if Result then Result := StopPanel;
  if not Result then SuppressibleMsgBox('请先恢复桌面分辨率并退出 AeroPanel。',mbError,MB_OK,IDOK);
end;
