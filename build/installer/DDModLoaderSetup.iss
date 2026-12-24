; 打包步骤（在 guest 上，用户做）：
;   1. 重新构建一次加载器和 DDCore（xmake build DDModLoader DDCore DDModLoaderGUI），记下加载器版本号（日志里的「加载器版本」，
;      也是 build/loader_build_counter.txt 里的日期加次数，例如 2026.12.22.1）。每次打包都要重新构建，版本号才分得清是哪个包
;   2. 把 DDModLoader.dll、DDModLoaderGUI.exe、DDCore.dll 换进 Inno Setup 目录，这个脚本也复制过去
;   3. ISCC /DMyAppVersion=<加载器版本号> DDModLoaderSetup.iss
; 改过脚本以后先跑 installer/test_installer.py（build、run）
; 默认版本号，不传参数也能编译；正式打包建议用 ISCC /DMyAppVersion=<加载器版本号> 显式传入
#ifndef MyAppVersion
  #define MyAppVersion "2026.12.19.1"
#endif

#define MyAppNameEn "Darkest Dungeon Mod Loader"
#define MyAppNameZh "暗黑地牢 MOD 加载器"
; 韩文、日文的游戏名照游戏自己的写法（localization\arena_base.string_table.xml、miscellaneous.string_table.xml）
#define MyAppNameKo "다키스트 던전 MOD 로더"
#define MyAppNameJa "ダーケスト・ダンジョン MOD ローダー"
#define MyAppNameDe "Darkest Dungeon MOD-Loader"
#define MyAppNameFr "Chargeur de MOD de Darkest Dungeon"
#define MyAppPublisher "InuiDame"
#define MyAppCopyright "Copyright (C) 2026 InuiDame"
#define MyAppExeName "DDModLoaderGUI.exe"

[Setup]
; 要求管理员权限（必须，否则无法写入 Program Files）
PrivilegesRequired=admin
; AppId 决定升级时认不认得上次装的。以前没有写，Inno 用随语言变的 AppName 代替，换一种语言升级就多出一个卸载程序。
; 写成原来的中文名，可以接上中文安装的记录；其余语言的旧记录由 RemoveOldUninstallers 清理。以后不要改
AppId=暗黑地牢 MOD 加载器
AppName={code:GetLocalizedAppName}
AppVersion={#MyAppVersion}
VersionInfoVersion={#MyAppVersion}
VersionInfoProductVersion={#MyAppVersion}
VersionInfoProductName=暗黑地牢 MOD 加载器
VersionInfoDescription=暗黑地牢 MOD 加载器安装程序
VersionInfoCompany={#MyAppPublisher}
VersionInfoCopyright={#MyAppCopyright}
AppPublisher={#MyAppPublisher}
UsePreviousLanguage=no
; 默认安装到游戏根目录下的 DDModLoader 文件夹
DefaultDirName={code:GetGameRoot}\DDModLoader
DisableProgramGroupPage=yes
OutputDir=.\Output
OutputBaseFilename=DDModLoader_Setup
Compression=lzma
SolidCompression=yes
WizardStyle=modern
; 安装程序自身与 GUI 使用同一个图标
SetupIconFile=DDModLoaderGUI.ico
UninstallDisplayIcon={app}\{#MyAppExeName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesesimplified"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"
Name: "korean"; MessagesFile: "compiler:Languages\Korean.isl"
Name: "japanese"; MessagesFile: "compiler:Languages\Japanese.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

[CustomMessages]
; ---- English ----
english.DD_ConfirmGameRootTitle=Confirm Game Folder
english.DD_ConfirmGameRootDesc=Please select the Darkest Dungeon game root folder (the one containing the 'mods' folder).
english.DD_ConfirmGameRootSubDesc=The installer will install the mod loader into the DDModLoader subfolder and inject dbghelp.dll into the win64 folder.
english.DD_InvalidGameRoot=The selected folder does not look like a Darkest Dungeon game root:%n%1%n%nPlease select the parent folder that contains 'mods', '_windows' or '_windowsnosteam' (the game root).
english.DD_GameRootCorrected=Automatically detected the game root folder:%n%1
english.DD_DllNotFound=DDModLoader.dll was not found in the installation folder. Installation may be incomplete.
english.DD_GameRunning=The file below is in use or cannot be written. Close the game (and the configuration tool), then try again.%n%n%1
english.DD_LoaderWriteFailed=The mod loader could not be written, so mods will NOT load:%n%n%1%n%nReason: %2%n%nAntivirus software often blocks this file. Allow it (or add the game folder to the exclusion list), make sure the game is closed, then run this installer again.
english.DD_LoaderBackupFailed=The mod loader was NOT installed, so mods will not load. This folder already has a dbghelp.dll that belongs to another program. It could not be backed up, so it was left as it is:%n%n%1%n%nReason: %2%n%nSee whether something named dbghelp.dll.bak is already there, or whether antivirus software blocked the copy. You can also move the original file somewhere else yourself. Then run this installer again.
english.DD_LoaderRemoveFailed=The mod loader could not be removed. Close the game and delete this file yourself:%n%n%1
english.DD_RestoreFailed=The original dbghelp.dll could not be put back (antivirus software may have blocked it). Please rename this file to dbghelp.dll yourself:%n%n%1
english.DD_ShortcutName=Darkest Dungeon Mod Loader
english.DD_LaunchApp=Launch Darkest Dungeon Mod Loader

; ---- 简体中文 ----
chinesesimplified.DD_ConfirmGameRootTitle=确认游戏目录
chinesesimplified.DD_ConfirmGameRootDesc=请选择《暗黑地牢》的游戏根目录（包含 mods 文件夹的那个目录）
chinesesimplified.DD_ConfirmGameRootSubDesc=安装程序将把 MOD 加载器安装到此目录下的 DDModLoader 文件夹，并将 dbghelp.dll 注入到 win64 目录。
chinesesimplified.DD_InvalidGameRoot=所选目录不像是《暗黑地牢》的游戏根目录：%n%1%n%n请选择包含 mods、_windows 或 _windowsnosteam 文件夹的上一级目录（游戏根目录）。
chinesesimplified.DD_GameRootCorrected=已自动识别到游戏根目录：%n%1
chinesesimplified.DD_DllNotFound=安装目录中未找到 DDModLoader.dll，安装可能不完整。
chinesesimplified.DD_GameRunning=下面的文件正在使用，或者没有写入权限。请先退出游戏（和配置工具）再继续。%n%n%1
chinesesimplified.DD_LoaderWriteFailed=加载器没有写进去，MOD 不会被加载：%n%n%1%n%n原因：%2%n%n这个文件经常被杀毒软件拦截。请在杀毒软件里放行（或者把游戏目录加入信任），确认游戏已经退出，再重新运行安装程序。
chinesesimplified.DD_LoaderBackupFailed=加载器没有装进去，MOD 不会被加载。这个目录里已经有别的程序的 dbghelp.dll，没能先备份它，所以没有覆盖：%n%n%1%n%n原因：%2%n%n请看看旁边是不是有名叫 dbghelp.dll.bak 的东西占着位置，或者复制被杀毒软件拦截了；也可以自己把原来的文件移到别处。然后重新运行安装程序。
chinesesimplified.DD_LoaderRemoveFailed=加载器没有删掉。请退出游戏，然后手动删除这个文件：%n%n%1
chinesesimplified.DD_RestoreFailed=原来的 dbghelp.dll 没能放回去（可能被杀毒软件拦截）。请手动把下面这个文件改名为 dbghelp.dll：%n%n%1
chinesesimplified.DD_ShortcutName=暗黑地牢 MOD 加载器
chinesesimplified.DD_LaunchApp=启动暗黑地牢 MOD 加载器

; ---- 한국어 ----
korean.DD_ConfirmGameRootTitle=게임 폴더 확인
korean.DD_ConfirmGameRootDesc=다키스트 던전 게임 루트 폴더('mods' 폴더가 있는 폴더)를 선택하세요.
korean.DD_ConfirmGameRootSubDesc=설치 프로그램은 모드 로더를 DDModLoader 하위 폴더에 설치하고 dbghelp.dll을 win64 폴더에 넣습니다.
korean.DD_InvalidGameRoot=선택한 폴더가 다키스트 던전 게임 루트가 아닙니다:%n%1%n%n'mods', '_windows' 또는 '_windowsnosteam' 폴더가 있는 상위 폴더(게임 루트)를 선택하세요.
korean.DD_GameRootCorrected=게임 루트 폴더를 자동으로 찾았습니다:%n%1
korean.DD_DllNotFound=설치 폴더에서 DDModLoader.dll을 찾을 수 없습니다. 설치가 불완전할 수 있습니다.
korean.DD_GameRunning=아래 파일이 사용 중이거나 쓸 수 없습니다. 게임(과 설정 도구)을 종료한 후 다시 시도하세요.%n%n%1
korean.DD_LoaderWriteFailed=모드 로더를 쓸 수 없어 MOD가 로드되지 않습니다:%n%n%1%n%n원인: %2%n%n이 파일은 백신 프로그램에 차단되는 경우가 많습니다. 허용하거나 게임 폴더를 제외 목록에 추가하고, 게임이 꺼진 상태에서 설치 프로그램을 다시 실행하세요.
korean.DD_LoaderBackupFailed=모드 로더가 설치되지 않아 MOD가 로드되지 않습니다. 이 폴더에는 다른 프로그램의 dbghelp.dll이 이미 있습니다. 백업하지 못해서 덮어쓰지 않았습니다:%n%n%1%n%n원인: %2%n%ndbghelp.dll.bak이라는 이름의 항목이 이미 있는지, 백신이 복사를 차단했는지 확인하세요. 원래 파일을 직접 다른 곳으로 옮겨도 됩니다. 그런 다음 설치 프로그램을 다시 실행하세요.
korean.DD_LoaderRemoveFailed=모드 로더를 삭제하지 못했습니다. 게임을 종료한 뒤 직접 삭제하세요:%n%n%1
korean.DD_RestoreFailed=원래 dbghelp.dll을 복원하지 못했습니다(백신이 차단했을 수 있음). 아래 파일의 이름을 dbghelp.dll로 직접 바꾸세요:%n%n%1
korean.DD_ShortcutName=다키스트 던전 MOD 로더
korean.DD_LaunchApp=다키스트 던전 MOD 로더 실행

; ---- 日本語 ----
japanese.DD_ConfirmGameRootTitle=ゲームフォルダーの確認
japanese.DD_ConfirmGameRootDesc=ダーケスト・ダンジョンのゲームルートフォルダー（'mods' フォルダーがあるフォルダー）を選択してください。
japanese.DD_ConfirmGameRootSubDesc=インストーラーは MOD ローダーを DDModLoader サブフォルダーにインストールし、dbghelp.dll を win64 フォルダーに配置します。
japanese.DD_InvalidGameRoot=選択したフォルダーはゲームルートではありません：%n%1%n%n'mods'、'_windows' または '_windowsnosteam' を含む親フォルダー（ゲームルート）を選択してください。
japanese.DD_GameRootCorrected=ゲームルートフォルダーを自動的に検出しました：%n%1
japanese.DD_DllNotFound=インストール先に DDModLoader.dll がありません。インストールが不完全な可能性があります。
japanese.DD_GameRunning=以下のファイルが使用中か書き込めません。ゲーム（と設定ツール）を終了してから再試行してください。%n%n%1
japanese.DD_LoaderWriteFailed=MOD ローダーを書き込めなかったため、MOD は読み込まれません:%n%n%1%n%n理由: %2%n%nこのファイルはウイルス対策ソフトにブロックされることがあります。許可するかゲームフォルダーを除外リストに追加し、ゲームを終了してからインストーラーを再実行してください。
japanese.DD_LoaderBackupFailed=MOD ローダーはインストールされなかったため、MOD は読み込まれません。このフォルダーには別のプログラムの dbghelp.dll がすでにあります。バックアップできなかったため、上書きしませんでした:%n%n%1%n%n理由: %2%n%ndbghelp.dll.bak という名前のものがすでにないか、ウイルス対策ソフトがコピーをブロックしていないか確認してください。元のファイルを自分で別の場所に移動してもかまいません。その後、インストーラーを再実行してください。
japanese.DD_LoaderRemoveFailed=MOD ローダーを削除できませんでした。ゲームを終了後、手動で削除してください:%n%n%1
japanese.DD_RestoreFailed=元の dbghelp.dll を復元できませんでした（ウイルス対策ソフトにブロックされた可能性があります）。以下のファイル名を dbghelp.dll に変更してください:%n%n%1
japanese.DD_ShortcutName=ダーケスト・ダンジョン MOD ローダー
japanese.DD_LaunchApp=ダーケスト・ダンジョン MOD ローダーを起動

; ---- Deutsch ----
german.DD_ConfirmGameRootTitle=Spielordner bestätigen
german.DD_ConfirmGameRootDesc=Bitte wählen Sie das Spielverzeichnis von Darkest Dungeon (den Ordner mit dem 'mods'-Ordner).
german.DD_ConfirmGameRootSubDesc=Das Installationsprogramm installiert den Mod-Loader in den Unterordner DDModLoader und legt dbghelp.dll im win64-Ordner ab.
german.DD_InvalidGameRoot=Das gewählte Verzeichnis sieht nicht wie ein Darkest-Dungeon-Spielverzeichnis aus:%n%1%n%nBitte wählen Sie das übergeordnete Verzeichnis mit 'mods', '_windows' oder '_windowsnosteam' (Spielverzeichnis).
german.DD_GameRootCorrected=Spielverzeichnis automatisch erkannt:%n%1
german.DD_DllNotFound=DDModLoader.dll wurde im Installationsverzeichnis nicht gefunden. Die Installation ist möglicherweise unvollständig.
german.DD_GameRunning=Die folgende Datei wird verwendet oder kann nicht beschrieben werden. Bitte schließen Sie das Spiel (und das Konfigurationstool) und versuchen Sie es erneut.%n%n%1
german.DD_LoaderWriteFailed=Der Mod-Loader konnte nicht geschrieben werden, MODs werden NICHT geladen:%n%n%1%n%nGrund: %2%n%nDiese Datei wird oft von Antivirensoftware blockiert. Bitte freigeben (oder den Spielordner ausschließen), das Spiel schließen und das Installationsprogramm erneut ausführen.
german.DD_LoaderBackupFailed=Der Mod-Loader wurde NICHT installiert, MODs werden nicht geladen. In diesem Ordner liegt bereits eine dbghelp.dll eines anderen Programms. Sie konnte nicht gesichert werden und wurde deshalb nicht überschrieben:%n%n%1%n%nGrund: %2%n%nBitte prüfen Sie, ob dort bereits etwas mit dem Namen dbghelp.dll.bak liegt oder ob Antivirensoftware das Kopieren blockiert hat. Sie können die ursprüngliche Datei auch selbst an einen anderen Ort verschieben. Führen Sie danach das Installationsprogramm erneut aus.
german.DD_LoaderRemoveFailed=Der Mod-Loader konnte nicht entfernt werden. Bitte schließen Sie das Spiel und löschen Sie die Datei manuell:%n%n%1
german.DD_RestoreFailed=Die ursprüngliche dbghelp.dll konnte nicht wiederhergestellt werden (möglicherweise von Antivirensoftware blockiert). Bitte benennen Sie die folgende Datei manuell in dbghelp.dll um:%n%n%1
german.DD_ShortcutName=Darkest Dungeon MOD-Loader
german.DD_LaunchApp=Darkest Dungeon MOD-Loader starten

; ---- Français ----
french.DD_ConfirmGameRootTitle=Confirmer le dossier du jeu
french.DD_ConfirmGameRootDesc=Veuillez sélectionner le dossier racine de Darkest Dungeon (celui contenant le dossier 'mods').
french.DD_ConfirmGameRootSubDesc=Le programme d'installation placera le chargeur de MOD dans le sous-dossier DDModLoader et déposera dbghelp.dll dans le dossier win64.
french.DD_InvalidGameRoot=Le dossier choisi ne ressemble pas à une racine de Darkest Dungeon :%n%1%n%nVeuillez sélectionner le dossier parent contenant 'mods', '_windows' ou '_windowsnosteam' (racine du jeu).
french.DD_GameRootCorrected=Dossier racine du jeu détecté automatiquement :%n%1
french.DD_DllNotFound=DDModLoader.dll est introuvable dans le dossier d'installation. L'installation est peut-être incomplète.
french.DD_GameRunning=Le fichier ci-dessous est utilisé ou non accessible en écriture. Fermez le jeu (et l'outil de configuration), puis réessayez.%n%n%1
french.DD_LoaderWriteFailed=Le chargeur de MOD n'a pas pu être écrit ; les MOD ne seront PAS chargés :%n%n%1%n%nRaison : %2%n%nCe fichier est souvent bloqué par un antivirus. Autorisez-le (ou ajoutez le dossier du jeu aux exclusions), fermez le jeu, puis relancez le programme d'installation.
french.DD_LoaderBackupFailed=Le chargeur de MOD n'a PAS été installé ; les MOD ne seront pas chargés. Ce dossier contient déjà une dbghelp.dll d'un autre programme. Elle n'a pas pu être sauvegardée et n'a donc pas été remplacée :%n%n%1%n%nRaison : %2%n%nVérifiez si un élément nommé dbghelp.dll.bak existe déjà, ou si un antivirus a bloqué la copie. Vous pouvez aussi déplacer vous-même le fichier d'origine. Relancez ensuite le programme d'installation.
french.DD_LoaderRemoveFailed=Le chargeur de MOD n'a pas pu être supprimé. Fermez le jeu et supprimez le fichier manuellement :%n%n%1
french.DD_RestoreFailed=La dbghelp.dll d'origine n'a pas pu être restaurée (antivirus bloqué). Renommez manuellement le fichier ci-dessous en dbghelp.dll :%n%n%1
french.DD_ShortcutName=Chargeur de MOD de Darkest Dungeon
french.DD_LaunchApp=Lancer le chargeur de MOD de Darkest Dungeon

[Files]
; 释放 GUI 到指定目录
Source: "DDModLoaderGUI.exe"; DestDir: "{app}"; Flags: ignoreversion
; GPL-3.0 授权全文：随二进制一起分发，满足 GPL 的附带授权文本要求
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion
; MinHook.x64.dll (随预制 MOD 分发) 是 BSD 2-Clause，需附带版权声明与许可证
Source: "LICENSE-MinHook.txt"; DestDir: "{app}"; Flags: ignoreversion
; 释放 DLL 到指定目录，并在 [Code] 中处理移动
Source: "DDModLoader.dll"; DestDir: "{app}"; Flags: ignoreversion
; 面向 MOD 制作者的预制功能说明，释放到安装目录。.md 是 docs 版（带目录、含 DDCore 接口章节），.txt 保留兼容旧习惯
Source: "预制功能说明 Built-in Features.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "预制功能说明 Built-in Features.txt"; DestDir: "{app}"; Flags: ignoreversion
; 【新增】把整个 DD Mod Lib 目录递归复制到 游戏根\mods\DD Mod Lib
; 依赖 [Code] 中的 GetUserGameRoot 返回用户在向导页选择的游戏根目录
; 信任名单是每个玩家自己的，混在打包目录里也不能装进去
Source: "DD Mod Lib\*"; DestDir: "{code:GetUserGameRoot}\mods\DD Mod Lib"; Excludes: "DDModLoader.trust*"; \
    Flags: recursesubdirs createallsubdirs ignoreversion
; 预制插件的配置文件统一放到 DDModLoader\cfg，重新安装时保留玩家已修改的数值
Source: "cfg\*.cfg"; DestDir: "{code:GetUserGameRoot}\DDModLoader\cfg"; Flags: onlyifdoesntexist

[InstallDelete]
; hero_level_cap 已移除（2026-12-12）。从带它的旧包升级时文件还在，加载器会强制加载
Type: files; Name: "{code:GetUserGameRoot}\mods\DD Mod Lib\hero_level_cap.dll"

[Icons]
; 创建桌面快捷方式（名称随语言变化）
Name: "{autodesktop}\{cm:DD_ShortcutName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Run]
; 安装完成后可选立即运行配置工具（描述随语言变化）
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:DD_LaunchApp}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; 卸载时清理配置文件
Type: files; Name: "{code:GetGameRoot}\DDModLoader.cfg"
; 配置和日志都在安装目录下，不清理的话卸载后目录会残留
Type: filesandordirs; Name: "{app}\cfg"
Type: filesandordirs; Name: "{app}\ini"
Type: filesandordirs; Name: "{app}\log"

[Code]
const
  // 各个版本的加载器里都有 UTF-16 的 "DDModLoader.cfg"，系统的 dbghelp.dll 和别人的代理 DLL 里没有
  LoaderMarker = 'D'#0'D'#0'M'#0'o'#0'd'#0'L'#0'o'#0'a'#0'd'#0'e'#0'r'#0'.'#0'c'#0'f'#0'g'#0;
  // 游戏本体的等级阈值表。带 hero_level_cap 的旧包替换过它，留下的卸载记录会在卸载时把它删掉
  RosterVariables = '\campaign\roster\roster.variables.json';
  RosterOldBackup = '\campaign\roster\roster.variables.json.vanilla.bak';
  RosterKeep = '\campaign\roster\roster.variables.json.ddmodloader-keep';
  UninstallKeys = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\';
  OldAppNameCount = 5;

var
  GameRootPage: TInputDirWizardPage;
  LoaderFailed: Boolean;

// Inno 自带的 CopyFile 拿不到错误码，写不进去时说不出原因
function CopyFileW(ExistingName, NewName: String; FailIfExists: BOOL): BOOL;
  external 'CopyFileW@kernel32.dll stdcall';

// 根据当前语言返回应用名称，供 [Setup] 的 AppName 使用
function GetLocalizedAppName(Param: String): String;
begin
  if ActiveLanguage = 'chinesesimplified' then
    Result := '{#MyAppNameZh}'
  else if ActiveLanguage = 'korean' then
    Result := '{#MyAppNameKo}'
  else if ActiveLanguage = 'japanese' then
    Result := '{#MyAppNameJa}'
  else if ActiveLanguage = 'german' then
    Result := '{#MyAppNameDe}'
  else if ActiveLanguage = 'french' then
    Result := '{#MyAppNameFr}'
  else
    Result := '{#MyAppNameEn}';
end;

// 规范化路径：去首尾引号/空白、统一斜杠、去末尾反斜杠
function NormalizeDirPath(const Path: String): String;
begin
  Result := Trim(Path);
  if (Length(Result) >= 2) and (Result[1] = '"') and (Result[Length(Result)] = '"') then
    Result := Copy(Result, 2, Length(Result) - 2);
  Result := Trim(Result);
  StringChange(Result, '/', '\');
  while (Length(Result) > 0) and (Result[Length(Result)] = '\') do
    Delete(Result, Length(Result), 1);
end;

// 在字符串里从 Start 起找指定字符
function FindChar(const S: String; Ch: Char; Start: Integer): Integer;
var
  I: Integer;
begin
  Result := 0;
  for I := Start to Length(S) do
  begin
    if S[I] = Ch then
    begin
      Result := I;
      Exit;
    end;
  end;
end;

// 从 libraryfolders.vdf 的一行里提取 "path" "D:\\SteamLibrary" 的值
function ExtractLibraryPath(const Line: String): String;
var
  P1, P2, P3, P4: Integer;
begin
  Result := '';
  P1 := FindChar(Line, '"', 1);
  if P1 = 0 then Exit;
  P2 := FindChar(Line, '"', P1 + 1);
  if P2 = 0 then Exit;
  if Lowercase(Copy(Line, P1 + 1, P2 - P1 - 1)) <> 'path' then Exit;
  P3 := FindChar(Line, '"', P2 + 1);
  if P3 = 0 then Exit;
  P4 := FindChar(Line, '"', P3 + 1);
  if P4 = 0 then Exit;
  Result := Copy(Line, P3 + 1, P4 - P3 - 1);
  StringChange(Result, '\\', '\');
  Result := NormalizeDirPath(Result);
end;

// 以前用过的名字，除了中文名。没有写 AppId 的旧包（2026-12-20 和以前的）的卸载记录用它，桌面快捷方式也叫它。
// 这些是已经装出去的，界面上的名字改了，这里照旧（韩文、日文的 2026-12-23 改过）
function OldAppName(Index: Integer): String;
begin
  case Index of
    0: Result := 'Darkest Dungeon Mod Loader';
    1: Result := '다크에스트 던전 MOD 로더';
    2: Result := 'ダークエスト・ダンジョン MOD ローダー';
    3: Result := 'Darkest Dungeon MOD-Loader';
    4: Result := 'Chargeur de MOD de Darkest Dungeon';
  end;
end;

// 去掉用旧名字装在同一个目录里的卸载程序和它的记录。留着的话，它卸载时不带后来的修复，还会删掉新装的文件
procedure RemoveOldUninstallers;
var
  I: Integer;
  Key, AppDir, OldDir, Exe: String;
begin
  AppDir := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  for I := 0 to OldAppNameCount - 1 do
  begin
    Key := UninstallKeys + OldAppName(I) + '_is1';
    if RegQueryStringValue(HKLM32, Key, 'Inno Setup: App Path', OldDir) and
       (CompareText(RemoveBackslashUnlessRoot(OldDir), AppDir) = 0) then
    begin
      if RegQueryStringValue(HKLM32, Key, 'UninstallString', Exe) then
      begin
        Exe := RemoveQuotes(Exe);
        if (CompareText(ExtractFileDir(Exe), AppDir) = 0) and (Pos('unins', Lowercase(ExtractFileName(Exe))) = 1) then
        begin
          DeleteFile(Exe);
          DeleteFile(ChangeFileExt(Exe, '.dat'));
          DeleteFile(ChangeFileExt(Exe, '.msg'));
        end;
      end;
      RegDeleteKeyIncludingSubkeys(HKLM32, Key);
      Log('清理了旧的卸载记录 ' + Key);
    end;
  end;
end;

// 这次建了桌面快捷方式的话，旧名字的就多余了，去掉。没有建时旧的留着，它照样打得开
procedure RemoveOldShortcuts;
var
  I: Integer;
  Desktop, Current: String;
begin
  Desktop := ExpandConstant('{autodesktop}\');
  Current := CustomMessage('DD_ShortcutName');
  if not FileExists(Desktop + Current + '.lnk') then Exit;
  for I := 0 to OldAppNameCount - 1 do
    if CompareText(OldAppName(I), Current) <> 0 then
      DeleteFile(Desktop + OldAppName(I) + '.lnk');
end;

// 判断是否是有效的游戏根目录（先规范化，所有调用点都受益）
function IsValidGameRoot(const Path: String): Boolean;
var
  P: String;
begin
  P := NormalizeDirPath(Path);
  Result := DirExists(P + '\mods') or
            DirExists(P + '\_windows') or
            DirExists(P + '\_windowsnosteam');
end;

// 在指定 Steam 主目录及其 libraryfolders.vdf 列出的所有库里找游戏根目录
function TrySteamRoot(const SteamDir: String): String;
var
  Cand, VdfPath: String;
  Lines: array of string;
  I: Integer;
begin
  Result := '';
  if SteamDir = '' then Exit;
  Cand := NormalizeDirPath(SteamDir + '\steamapps\common\DarkestDungeon');
  if IsValidGameRoot(Cand) then
  begin
    Result := Cand;
    Exit;
  end;
  VdfPath := NormalizeDirPath(SteamDir + '\steamapps\libraryfolders.vdf');
  if not FileExists(VdfPath) then Exit;
  if not LoadStringsFromFile(VdfPath, Lines) then Exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
  begin
    Cand := ExtractLibraryPath(Lines[I]);
    if Cand = '' then Continue;
    Cand := NormalizeDirPath(Cand + '\steamapps\common\DarkestDungeon');
    if IsValidGameRoot(Cand) then
    begin
      Result := Cand;
      Exit;
    end;
  end;
end;

// 自动寻找游戏根目录：注册表主目录 + Steam 库目录
function GetGameRoot(Param: String): String;
var
  RegPath, Found: String;
begin
  Found := '';
  if RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', RegPath) then
    Found := TrySteamRoot(RegPath);
  if Found = '' then
  begin
    if RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Valve\Steam', 'InstallPath', RegPath) then
      Found := TrySteamRoot(RegPath);
  end;
  if Found <> '' then
    Result := Found
  else
    // 兜底：给一个常见路径，避免 DefaultDirName 为空
    Result := 'C:\Program Files (x86)\Steam\steamapps\common\DarkestDungeon';
end;

// 玩家选到了 mods / win64 等子目录时，向上回溯最多 4 层寻找游戏根
function ResolveGameRoot(const Path: String): String;
var
  Cur, Parent: String;
  I: Integer;
begin
  Result := Path;
  Cur := Path;
  for I := 1 to 4 do
  begin
    Parent := NormalizeDirPath(ExtractFileDir(Cur));
    if (Parent = '') or (Parent = Cur) then Break;
    if IsValidGameRoot(Parent) then
    begin
      Result := Parent;
      Exit;
    end;
    Cur := Parent;
  end;
end;

// 自定义安装页面：让用户确认或修改游戏目录
procedure InitializeWizard;
begin
  GameRootPage := CreateInputDirPage(wpSelectDir,
    ExpandConstant('{cm:DD_ConfirmGameRootTitle}'),
    ExpandConstant('{cm:DD_ConfirmGameRootDesc}'),
    ExpandConstant('{cm:DD_ConfirmGameRootSubDesc}'),
    False, '');
  GameRootPage.Add('');
  GameRootPage.Values[0] := GetGameRoot('');
end;

// 获取用户选择的游戏目录（规范化，供后续路径拼接使用）
function GetUserGameRoot(Param: String): String;
begin
  Result := NormalizeDirPath(GameRootPage.Values[0]);
end;

// 点击“下一步”时校验并自动纠正游戏目录
function NextButtonClick(CurPageID: Integer): Boolean;
var
  Raw, Resolved: String;
begin
  Result := True;
  if CurPageID = GameRootPage.ID then
  begin
    Raw := NormalizeDirPath(GameRootPage.Values[0]);
    GameRootPage.Values[0] := Raw;
    if not IsValidGameRoot(Raw) then
    begin
      Resolved := ResolveGameRoot(Raw);
      if Resolved <> Raw then
      begin
        GameRootPage.Values[0] := Resolved;
        MsgBox(FmtMessage(ExpandConstant('{cm:DD_GameRootCorrected}'), [Resolved]), mbInformation, MB_OK);
      end
      else
      begin
        MsgBox(FmtMessage(ExpandConstant('{cm:DD_InvalidGameRoot}'), [Raw]), mbError, MB_OK);
        Result := False;
      end;
    end;
  end;
end;

// 目标已存在时不覆盖，跨盘符时也能移动
procedure MigrateFile(const OldPath, NewPath: String);
begin
  if FileExists(OldPath) and not FileExists(NewPath) then
  begin
    ForceDirectories(ExtractFileDir(NewPath));
    if CopyFile(OldPath, NewPath, True) then
      DeleteFile(OldPath);
  end;
end;

// 旧版本把配置放在游戏根目录和用户目录，升级时迁移过来，否则玩家的设置会丢失
procedure MigrateLegacyFiles;
var
  GameRoot, OldDir: String;
begin
  GameRoot := GameRootPage.Values[0];
  OldDir := ExpandConstant('{localappdata}\DDModLoader');
  MigrateFile(GameRoot + '\DDModLoader.cfg', GameRoot + '\DDModLoader\cfg\DDModLoader.cfg');
  MigrateFile(OldDir + '\extra_mods.cfg', GameRoot + '\DDModLoader\cfg\extra_mods.cfg');
  MigrateFile(OldDir + '\gui.ini', ExpandConstant('{app}\ini\gui.ini'));
  DeleteFile(OldDir + '\DDModLoader.log');
  RemoveDir(OldDir);
end;

// 这个 DLL 是不是我们自己的加载器（任何版本）
function IsOurLoader(const Path: String): Boolean;
var
  Content: AnsiString;
begin
  Result := LoadStringFromFile(Path, Content) and (Pos(LoaderMarker, Content) > 0);
end;

// 文件存在但现在不能写：游戏正在运行，或者没有权限
function FileLocked(const Path: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if not FileExists(Path) then Exit;
  try
    Stream := TFileStream.Create(Path, fmOpenReadWrite or fmShareDenyNone);
    Stream.Free;
  except
    Result := True;
  end;
end;

// 返回两个 win64 目录里第一个正被占用的加载器，没有时返回空串
function LockedLoader(const GameRoot: String): String;
begin
  Result := GameRoot + '\_windows\win64\dbghelp.dll';
  if FileLocked(Result) then Exit;
  Result := GameRoot + '\_windowsnosteam\win64\dbghelp.dll';
  if FileLocked(Result) then Exit;
  Result := '';
end;

// 游戏正在运行时不开始安装：DD Mod Lib 换了新版、dbghelp.dll 还是旧版的话，两者会对不上
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Locked: String;
begin
  Result := '';
  Locked := LockedLoader(GameRootPage.Values[0]);
  if Locked <> '' then
    Result := FmtMessage(CustomMessage('DD_GameRunning'), [Locked]);
end;

// 把加载器写成 Dir\dbghelp.dll。原来的 dbghelp.dll 不是我们的才备份成 .bak，卸载时还原；备份不成就不覆盖
procedure InstallLoader(const Source, Dir: String);
var
  Target, Backup: String;
  BackedUp: Boolean;
  Code: Integer;
begin
  if not DirExists(Dir) then Exit;
  Target := Dir + '\dbghelp.dll';
  Backup := Target + '.bak';
  BackedUp := False;

  // 2026-12 以前的安装包升级时会把自己的旧加载器存成 .bak，卸载时又还原回去
  if FileExists(Backup) and IsOurLoader(Backup) then
    DeleteFile(Backup);
  // 备份用复制，不用改名：写入被拒（杀毒软件拦截这个文件名）时，原来的文件还在原处
  if FileExists(Target) and not IsOurLoader(Target) and not FileExists(Backup) then
  begin
    BackedUp := CopyFileW(Target, Backup, True);
    if not BackedUp then
    begin
      Code := DLLGetLastError;
      Log(Format('没能备份原来的 %s，错误码 %d，没有覆盖它', [Target, Code]));
      LoaderFailed := True;
      SuppressibleMsgBox(FmtMessage(CustomMessage('DD_LoaderBackupFailed'), [Target, SysErrorMessage(Code)]), mbError, MB_OK, IDOK);
      Exit;
    end;
  end;

  if CopyFileW(Source, Target, False) then
  begin
    Log('加载器已写入 ' + Target);
    Exit;
  end;
  Code := DLLGetLastError;
  Log(Format('加载器写入失败 %s，错误码 %d', [Target, Code]));
  if BackedUp then
    DeleteFile(Backup);
  LoaderFailed := True;
  SuppressibleMsgBox(FmtMessage(CustomMessage('DD_LoaderWriteFailed'), [Target, SysErrorMessage(Code)]), mbError, MB_OK, IDOK);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  GameRoot, DllSource: String;
begin
  GameRoot := GameRootPage.Values[0];

  if CurStep = ssInstall then
  begin
    RemoveOldUninstallers;
    MigrateLegacyFiles;
    // 旧包把本体的阈值表换成了 8 级，原文件在 .vanilla.bak
    if FileExists(GameRoot + RosterOldBackup) and DeleteFile(GameRoot + RosterVariables) then
      RenameFile(GameRoot + RosterOldBackup, GameRoot + RosterVariables);
  end;

  if CurStep = ssPostInstall then
  begin
    RemoveOldShortcuts;
    if not DirExists(GameRoot) then Exit;

    // 把 GameRoot 落盘，供卸载时读取
    RegWriteStringValue(HKCU, 'Software\DDModLoader', 'GameRoot', GameRoot);

    DllSource := ExpandConstant('{app}\DDModLoader.dll');
    if not FileExists(DllSource) then
    begin
      LoaderFailed := True;
      SuppressibleMsgBox(ExpandConstant('{cm:DD_DllNotFound}'), mbError, MB_OK, IDOK);
      Exit;
    end;

    InstallLoader(DllSource, GameRoot + '\_windows\win64');
    InstallLoader(DllSource, GameRoot + '\_windowsnosteam\win64');
  end;
end;

// 加载器没写进去时，安装程序的退出码不能是 0
function GetCustomSetupExitCode: Integer;
begin
  Result := 0;
  if LoaderFailed then Result := 100;
end;

// 安装时记下的游戏目录。没有记录（用另一个管理员账号卸载、注册表清理过）或者目录已经不在时，看安装目录的上一级是不是，
// 默认就装在那里。都不是时返回 False
function UninstallGameRoot(var GameRoot: String): Boolean;
begin
  Result := RegQueryStringValue(HKCU, 'Software\DDModLoader', 'GameRoot', GameRoot) and DirExists(GameRoot);
  if not Result then
  begin
    GameRoot := ExtractFileDir(RemoveBackslashUnlessRoot(ExpandConstant('{app}')));
    Result := IsValidGameRoot(GameRoot);
    if Result then Log('没有记下的游戏目录，用安装目录的上一级 ' + GameRoot);
  end;
end;

function InitializeUninstall: Boolean;
var
  GameRoot, Locked: String;
begin
  Result := True;
  if not UninstallGameRoot(GameRoot) then Exit;
  Locked := LockedLoader(GameRoot);
  if Locked <> '' then
  begin
    SuppressibleMsgBox(FmtMessage(CustomMessage('DD_GameRunning'), [Locked]), mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

// 删掉我们的加载器，把原来别人的 dbghelp.dll 还原回去
procedure RemoveLoader(const Dir: String);
var
  Target, Backup: String;
begin
  Target := Dir + '\dbghelp.dll';
  Backup := Target + '.bak';
  if FileExists(Target) and IsOurLoader(Target) and not DeleteFile(Target) then
    SuppressibleMsgBox(FmtMessage(CustomMessage('DD_LoaderRemoveFailed'), [Target]), mbError, MB_OK, IDOK);
  if not FileExists(Backup) then Exit;
  if IsOurLoader(Backup) then
    DeleteFile(Backup)
  else if not FileExists(Target) and not RenameFile(Backup, Target) then
    SuppressibleMsgBox(FmtMessage(CustomMessage('DD_RestoreFailed'), [Backup]), mbError, MB_OK, IDOK);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  GameRoot, ModLibDir: String;
  I: Integer;
begin
  if not UninstallGameRoot(GameRoot) then Exit;

  // 卸载记录开始删文件之前，先留一份本体的阈值表
  if (CurUninstallStep = usUninstall) and FileExists(GameRoot + RosterVariables) then
    CopyFile(GameRoot + RosterVariables, GameRoot + RosterKeep, False);

  if CurUninstallStep = usPostUninstall then
  begin
    if FileExists(GameRoot + RosterKeep) then
    begin
      if FileExists(GameRoot + RosterVariables) then
        DeleteFile(GameRoot + RosterKeep)
      else
        RenameFile(GameRoot + RosterKeep, GameRoot + RosterVariables);
    end;

    RemoveLoader(GameRoot + '\_windows\win64');
    RemoveLoader(GameRoot + '\_windowsnosteam\win64');

    // DD Mod Lib 由加载器强制加载，属于安装器托管内容，整目录清理
    ModLibDir := GameRoot + '\mods\DD Mod Lib';
    if DirExists(ModLibDir) then
      DelTree(ModLibDir, True, True, True);

    DeleteFile(GameRoot + '\DDModLoader.cfg');
    // 配置工具的信任名单。导出的 DDModLoader.trust-*.txt 是玩家自己的备份，留着
    DeleteFile(GameRoot + '\DDModLoader.trust.txt');
    DeleteFile(GameRoot + '\DDModLoader.trust.txt.tmp');

    // 旧包建的桌面快捷方式记在被 RemoveOldUninstallers 清理掉的记录里，升级时没有建新的就还在
    for I := 0 to OldAppNameCount - 1 do
      DeleteFile(ExpandConstant('{autodesktop}\') + OldAppName(I) + '.lnk');

    // 自定义安装目录时配置和日志不在 {app} 下，这里按游戏目录再清理一次
    DelTree(GameRoot + '\DDModLoader\cfg', True, True, True);
    DelTree(GameRoot + '\DDModLoader\log', True, True, True);
    RemoveDir(GameRoot + '\DDModLoader');

    RegDeleteKeyIncludingSubkeys(HKCU, 'Software\DDModLoader');
  end;
end;
