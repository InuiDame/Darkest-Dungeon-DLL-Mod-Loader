#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include "framework.h"
#include "DDModLoaderGUI.h"
#include "Resource.h"
#include "../../common/dll_config.h"
#include "../../common/dll_risk.h"
#include "../../common/dll_trust.h"

#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <set>
#include <memory>
#include <cwctype>
#include <cstring>
#include <cstdio>
#include <algorithm>


#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

// ListView 分组折叠通知是未公开但被广泛使用的通知码（WinForms/AutoIt 均依赖它）。
// 数值来自 LVN_FIRST - 88；SDK 未定义，这里用独立名字避免与将来 SDK 冲突。
#define DD_LVN_GROUPINFO (LVN_FIRST - 88)
struct NMLVGROUP_DD {
    NMHDR hdr;
    int iGroupId;
    UINT uNewState;
    UINT uOldState;
};

// ---------- 本地化字符串 ----------
struct LocStrings {
    const wchar_t* appTitle;
    const wchar_t* colModName;
    const wchar_t* colDllName;
    const wchar_t* colFullPath;
    const wchar_t* btnRefresh;
    const wchar_t* btnEnableAll;
    const wchar_t* btnDisableAll;
    const wchar_t* btnGroupView;
    const wchar_t* btnFlatView;
    const wchar_t* btnChooseRoot;
    const wchar_t* btnLaunchSteam;
    const wchar_t* btnLaunchOffline;
    const wchar_t* menuLaunchOffline64;
    const wchar_t* menuLaunchOffline32;
    const wchar_t* btnSave;
    const wchar_t* msgSaved;
    const wchar_t* msgInfoTitle;
    const wchar_t* msgErrorTitle;
    const wchar_t* msgSteamFail;
    const wchar_t* msgOfflineNotFoundFmt;
    const wchar_t* msgOfflineFail;
    const wchar_t* msgNoGameRoot;
    const wchar_t* msgPickRootTitle;
    const wchar_t* msgInvalidRootFmt;
    const wchar_t* unknownMod;
    const wchar_t* menuEnableDll;
    const wchar_t* menuDisableDll;
    const wchar_t* menuEnableMod;
    const wchar_t* menuDisableMod;
    // ---- 新增：额外 MOD 目录 ----
    const wchar_t* btnAddExtra;
    const wchar_t* btnRemoveExtra;
    const wchar_t* msgPickExtraTitle;
    const wchar_t* msgExtraInvalidFmt;
    const wchar_t* msgExtraDup;
    const wchar_t* msgNoExtraDirs;
    // ---- 加载顺序 ----
    const wchar_t* btnMoveUp;
    const wchar_t* btnMoveDown;
    const wchar_t* colOrder;
    const wchar_t* msgNoSelection;
    // ---- 现代化 UI / 风险提示 ----
    const wchar_t* colRisk;
    const wchar_t* searchHint;
    const wchar_t* detailTitle;
    const wchar_t* detailNoSel;
    const wchar_t* detailClean;
    const wchar_t* detailScanning;
    const wchar_t* detailRiskCountFmt;
    const wchar_t* detailImportsFmt;
    const wchar_t* detailEvidenceLabel;
    const wchar_t* disclaimer;
    const wchar_t* filterAll;
    const wchar_t* filterEnabled;
    const wchar_t* filterRisky;
    const wchar_t* filterNetwork;
    // ---- 信任备注 / MD5 ----
    const wchar_t* colTrust;
    const wchar_t* btnTrustAdd;
    const wchar_t* btnTrustRemove;
    const wchar_t* btnExportTrust;
    const wchar_t* trustUnknown;
    const wchar_t* trustTrusted;
    const wchar_t* trustChanged;
    const wchar_t* detailMd5Fmt;
    const wchar_t* detailNoteLabel;
    const wchar_t* detailTrustLabel;
    const wchar_t* noteNone;
    const wchar_t* trustSaved;
    const wchar_t* trustRemoved;
    const wchar_t* trustNoSel;
    const wchar_t* trustMd5Fail;
    const wchar_t* trustFileFmt;
    const wchar_t* trustDocTitle;
    // ---- 语言切换 ----
    const wchar_t* btnLanguage;
    const wchar_t* langMenuTitle;
};

static const LocStrings kZh = {
    L"DDModLoader 配置工具",
    L"MOD 名称",
    L"DLL 名称",
    L"完整路径",
    L"刷新",
    L"全启用",
    L"全禁用",
    L"按 MOD 收纳",
    L"平铺列表",
    L"选择游戏目录",
    L"从 Steam 启动",
    L"启动离线版",
    L"启动 64 位版本 (win64)",
    L"启动 32 位版本 (win32)",
    L"保存",
    L"配置已保存到 DDModLoader.cfg。",
    L"提示",
    L"错误",
    L"无法通过 Steam 启动游戏。\n请确认 Steam 已安装并处于登录状态。",
    L"未找到离线版可执行文件：\n%s\n\n如果你只安装了 Steam 版，请使用「从 Steam 启动」。",
    L"启动离线版游戏失败。",
    L"未能自动找到《暗黑地牢》的游戏根目录。\n\n"
    L"请点击「选择游戏目录」手动指定游戏根（含 _windows 或 _windowsnosteam 的目录），"
    L"或将本程序放到游戏根目录附近。",
    L"选择《暗黑地牢》游戏根目录",
    L"所选目录不是有效的《暗黑地牢》游戏根目录：\n%s\n\n"
    L"目录中应包含 _windows\\win64\\Darkest.exe 或 _windowsnosteam\\win64\\Darkest.exe。",
    L"(未知)",
    L"启用此 DLL",
    L"禁用此 DLL",
    L"启用此 MOD 全部",
    L"禁用此 MOD 全部",
    // 新增
    L"添加 MOD 目录",
    L"移除 MOD 目录",
    L"选择额外 MOD 目录（例如 MO2 的 mods 目录）",
    L"所选目录无效或不存在：\n%s",
    L"该目录已在列表中。",
    L"当前没有额外的 MOD 目录。",
    // 加载顺序
    L"上移",
    L"下移",
    L"顺序",
    L"请先在列表中选择一个 DLL。",
    // 现代化 UI / 风险提示
    L"风险",
    L"搜索 MOD 或 DLL…",
    L"风险详情",
    L"选择一个 DLL 查看静态分析结果。",
    L"未发现可疑的 API 或字符串。\r\n这不代表绝对安全，仅表示静态扫描未命中规则。",
    L"正在分析…",
    L"%d 项风险提示",
    L"导入 %d 个 DLL，%zu 个函数",
    L"命中依据：",
    L"静态启发式提示，非病毒判定；联网/动态加载在 MOD 中常见。请结合来源自行判断。",
    L"全部",
    L"已启用",
    L"有风险",
    L"会联网",
    // 信任备注 / MD5
    L"信任",
    L"记为可信",
    L"移除信任",
    L"导出名单",
    L"未记录",
    L"已验证 ✓",
    L"已变更 ⚠",
    L"MD5: %s",
    L"组件说明：",
    L"信任状态：",
    L"（无内置备注）",
    L"已记录为可信，MD5 基线已保存。",
    L"已从信任名单移除。",
    L"请先在列表中选择一个 DLL。",
    L"无法计算该文件的 MD5（文件不可读）。",
    L"%s（%s）",
    L"DDModLoader 信任名单",
    // 语言切换
    L"语言",
    L"切换界面语言",
};

static const LocStrings kEn = {
    L"DDModLoader Config Tool",
    L"Mod Name",
    L"DLL Name",
    L"Full Path",
    L"Refresh",
    L"Enable All",
    L"Disable All",
    L"Group by Mod",
    L"Flat List",
    L"Choose Game Folder",
    L"Launch via Steam",
    L"Launch Offline",
    L"Launch 64-bit version (win64)",
    L"Launch 32-bit version (win32)",
    L"Save",
    L"Configuration saved to DDModLoader.cfg.",
    L"Info",
    L"Error",
    L"Failed to launch the game via Steam.\nPlease make sure Steam is installed and signed in.",
    L"Offline executable not found:\n%s\n\nIf you only have the Steam version, please use \"Launch via Steam\".",
    L"Failed to launch the offline game.",
    L"Unable to locate the Darkest Dungeon game root folder.\n\n"
    L"Please click \"Choose Game Folder\" to pick the game root manually "
    L"(the folder containing _windows or _windowsnosteam), "
    L"or place this program near the game root folder.",
    L"Choose Darkest Dungeon game root folder",
    L"The selected folder is not a valid Darkest Dungeon game root:\n%s\n\n"
    L"It should contain _windows\\win64\\Darkest.exe or _windowsnosteam\\win64\\Darkest.exe.",
    L"(Unknown)",
    L"Enable this DLL",
    L"Disable this DLL",
    L"Enable all in this MOD",
    L"Disable all in this MOD",
    // 新增
    L"Add Mod Folder",
    L"Remove Mod Folder",
    L"Choose an extra mod folder (e.g. MO2's mods folder)",
    L"The selected folder is invalid or does not exist:\n%s",
    L"This folder is already in the list.",
    L"There are no extra mod folders configured.",
    // Load order
    L"Move Up",
    L"Move Down",
    L"Order",
    L"Please select a DLL in the list first.",
    // Modern UI / risk hints
    L"Risk",
    L"Search mod or DLL...",
    L"Risk details",
    L"Select a DLL to see static analysis results.",
    L"No suspicious API or string found.\r\nThis is not proof of safety, only that no rule matched.",
    L"Analyzing...",
    L"%d risk hints",
    L"Imports %d DLLs, %zu functions",
    L"Evidence:",
    L"Heuristic hints only, not a virus verdict; networking/dynamic loading are common in mods.",
    L"All",
    L"Enabled",
    L"Risky",
    L"Network",
    // Trust note / MD5
    L"Trust",
    L"Trust it",
    L"Remove trust",
    L"Export list",
    L"Unlisted",
    L"Verified \x2713",
    L"Changed \x26A0",
    L"MD5: %s",
    L"Component:",
    L"Trust:",
    L"(no built-in note)",
    L"Marked as trusted; MD5 baseline saved.",
    L"Removed from the trust list.",
    L"Please select a DLL in the list first.",
    L"Cannot compute MD5 (file unreadable).",
    L"%s (%s)",
    L"DDModLoader Trust List",
    // Language switcher
    L"Language",
    L"Switch UI language",
};

// ---------- 韩语 ----------
static const LocStrings kKo = {
    L"DDModLoader 설정 도구",
    L"MOD 이름",
    L"DLL 이름",
    L"전체 경로",
    L"새로고침",
    L"모두 활성화",
    L"모두 비활성화",
    L"MOD별 묶기",
    L"평면 목록",
    L"게임 폴더 선택",
    L"Steam에서 실행",
    L"오프라인 실행",
    L"64비트 버전 실행 (win64)",
    L"32비트 버전 실행 (win32)",
    L"저장",
    L"설정이 DDModLoader.cfg에 저장되었습니다.",
    L"알림",
    L"오류",
    L"Steam으로 게임을 실행할 수 없습니다.\nSteam이 설치되어 있고 로그인 상태인지 확인하세요.",
    L"오프라인 실행 파일을 찾을 수 없습니다:\n%s\n\nSteam 버전만 설치했다면 \"Steam에서 실행\"을 사용하세요.",
    L"오프라인 게임 실행에 실패했습니다.",
    L"《다크에스트 던전》 게임 루트 폴더를 찾을 수 없습니다.\n\n"
    L"\"게임 폴더 선택\"을 눌러 게임 루트(_windows 또는 _windowsnosteam이 포함된 폴더)를 직접 지정하거나, "
    L"이 프로그램을 게임 루트 근처에 두세요.",
    L"다크에스트 던전 게임 루트 폴더 선택",
    L"선택한 폴더가 올바른 다크에스트 던전 게임 루트가 아닙니다:\n%s\n\n"
    L"폴더에 _windows\\win64\\Darkest.exe 또는 _windowsnosteam\\win64\\Darkest.exe가 있어야 합니다.",
    L"(알 수 없음)",
    L"이 DLL 활성화",
    L"이 DLL 비활성화",
    L"이 MOD 전부 활성화",
    L"이 MOD 전부 비활성화",
    L"MOD 폴더 추가",
    L"MOD 폴더 제거",
    L"추가 MOD 폴더 선택 (예: MO2의 mods 폴더)",
    L"선택한 폴더가 없거나 잘못되었습니다:\n%s",
    L"이 폴더는 이미 목록에 있습니다.",
    L"추가 MOD 폴더가 없습니다.",
    L"위로",
    L"아래로",
    L"순서",
    L"먼저 목록에서 DLL을 선택하세요.",
    L"위험",
    L"MOD 또는 DLL 검색…",
    L"위험 분석",
    L"DLL을 선택하면 정적 분석 결과가 표시됩니다.",
    L"의심스러운 API나 문자열이 없습니다.\r\n절대 안전하다는 뜻이 아니라, 정적 검사에서 규칙에 걸리지 않았다는 뜻입니다.",
    L"분석 중…",
    L"위험 힌트 %d개",
    L"DLL %d개, 함수 %zu개 가져옴",
    L"근거:",
    L"정적 휴리스틱 힌트이며 바이러스 판정이 아닙니다. 네트워크/동적 로딩은 MOD에서 흔합니다. 출처를 확인하세요.",
    L"전체",
    L"활성화됨",
    L"위험 있음",
    L"네트워크",
    L"신뢰",
    L"신뢰 등록",
    L"신뢰 해제",
    L"목록 내보내기",
    L"미기록",
    L"확인됨 \x2713",
    L"변경됨 \x26A0",
    L"MD5: %s",
    L"구성 요소:",
    L"신뢰 상태:",
    L"(내장 설명 없음)",
    L"신뢰할 수 있음으로 기록했습니다. MD5 기준값이 저장되었습니다.",
    L"신뢰 목록에서 제거했습니다.",
    L"먼저 목록에서 DLL을 선택하세요.",
    L"파일을 읽을 수 없어 MD5를 계산할 수 없습니다.",
    L"%s (%s)",
    L"DDModLoader 신뢰 목록",
    L"언어",
    L"UI 언어 변경",
};

// ---------- 日语 ----------
static const LocStrings kJa = {
    L"DDModLoader 設定ツール",
    L"MOD 名",
    L"DLL 名",
    L"フルパス",
    L"更新",
    L"すべて有効化",
    L"すべて無効化",
    L"MOD でまとめる",
    L"フラット一覧",
    L"ゲームフォルダーを選択",
    L"Steam で起動",
    L"オフラインで起動",
    L"64ビット版を起動 (win64)",
    L"32ビット版を起動 (win32)",
    L"保存",
    L"設定を DDModLoader.cfg に保存しました。",
    L"情報",
    L"エラー",
    L"Steam でゲームを起動できませんでした。\nSteam がインストールされ、ログインしていることを確認してください。",
    L"オフライン版の実行ファイルが見つかりません:\n%s\n\nSteam 版のみの場合は \"Steam で起動\" を使用してください。",
    L"オフライン版ゲームの起動に失敗しました。",
    L"ダークエスト・ダンジョンのゲームルートフォルダーが見つかりませんでした。\n\n"
    L"\"ゲームフォルダーを選択\" を押してゲームルート (_windows または _windowsnosteam を含むフォルダー) を指定するか、"
    L"このプログラムをゲームルートの近くに置いてください。",
    L"ダークエスト・ダンジョンのゲームルートフォルダーを選択",
    L"選択したフォルダーは有効なゲームルートではありません:\n%s\n\n"
    L"_windows\\win64\\Darkest.exe または _windowsnosteam\\win64\\Darkest.exe が必要です。",
    L"(不明)",
    L"この DLL を有効化",
    L"この DLL を無効化",
    L"この MOD をすべて有効化",
    L"この MOD をすべて無効化",
    L"MOD フォルダーを追加",
    L"MOD フォルダーを削除",
    L"追加の MOD フォルダーを選択 (例: MO2 の mods フォルダー)",
    L"選択したフォルダーが無効か存在しません:\n%s",
    L"このフォルダーはすでに一覧にあります。",
    L"追加の MOD フォルダーはありません。",
    L"上へ",
    L"下へ",
    L"順序",
    L"先に一覧で DLL を選択してください。",
    L"リスク",
    L"MOD または DLL を検索…",
    L"リスク詳細",
    L"DLL を選択すると静的解析結果が表示されます。",
    L"疑わしい API や文字列は見つかりませんでした。\r\n絶対に安全という意味ではなく、静的スキャンでルールに一致しなかっただけです。",
    L"解析中…",
    L"リスクのヒント %d 件",
    L"%d 個の DLL、%zu 個の関数をインポート",
    L"根拠:",
    L"静的ヒューリスティックのヒントであり、ウイルス判定ではありません。通信や動的ロードは MOD で一般的です。出所を確認してください。",
    L"すべて",
    L"有効",
    L"リスクあり",
    L"ネットワーク",
    L"信頼",
    L"信頼に登録",
    L"信頼を解除",
    L"一覧を書き出し",
    L"未登録",
    L"確認済み \x2713",
    L"変更あり \x26A0",
    L"MD5: %s",
    L"コンポーネント:",
    L"信頼状態:",
    L"(組み込み説明なし)",
    L"信頼済みとして記録しました。MD5 の基準値を保存しました。",
    L"信頼一覧から削除しました。",
    L"先に一覧で DLL を選択してください。",
    L"ファイルを読み込めないため MD5 を計算できません。",
    L"%s (%s)",
    L"DDModLoader 信頼一覧",
    L"言語",
    L"UI 言語を変更",
};

// ---------- 德语 ----------
static const LocStrings kDe = {
    L"DDModLoader-Konfiguration",
    L"MOD-Name",
    L"DLL-Name",
    L"Vollständiger Pfad",
    L"Aktualisieren",
    L"Alle aktivieren",
    L"Alle deaktivieren",
    L"Nach MOD gruppieren",
    L"Flache Liste",
    L"Spielordner wählen",
    L"Über Steam starten",
    L"Offline starten",
    L"64-Bit-Version starten (win64)",
    L"32-Bit-Version starten (win32)",
    L"Speichern",
    L"Konfiguration in DDModLoader.cfg gespeichert.",
    L"Info",
    L"Fehler",
    L"Spiel konnte nicht über Steam gestartet werden.\nBitte prüfen, ob Steam installiert und angemeldet ist.",
    L"Offline-Exe nicht gefunden:\n%s\n\nWenn nur die Steam-Version installiert ist, bitte \"Über Steam starten\" verwenden.",
    L"Offline-Spiel konnte nicht gestartet werden.",
    L"Spielverzeichnis von Darkest Dungeon konnte nicht gefunden werden.\n\n"
    L"Bitte \"Spielordner wählen\" klicken und das Spielverzeichnis manuell angeben (mit _windows oder _windowsnosteam), "
    L"oder dieses Programm in die Nähe des Spielverzeichnisses legen.",
    L"Darkest-Dungeon-Spielverzeichnis wählen",
    L"Das gewählte Verzeichnis ist kein gültiges Spielverzeichnis:\n%s\n\n"
    L"Es muss _windows\\win64\\Darkest.exe oder _windowsnosteam\\win64\\Darkest.exe enthalten.",
    L"(Unbekannt)",
    L"Diese DLL aktivieren",
    L"Diese DLL deaktivieren",
    L"Alle in diesem MOD aktivieren",
    L"Alle in diesem MOD deaktivieren",
    L"MOD-Ordner hinzufügen",
    L"MOD-Ordner entfernen",
    L"Zusätzlichen MOD-Ordner wählen (z. B. MO2-Ordner mods)",
    L"Das gewählte Verzeichnis ist ungültig oder existiert nicht:\n%s",
    L"Dieses Verzeichnis ist bereits in der Liste.",
    L"Es sind keine zusätzlichen MOD-Ordner vorhanden.",
    L"Nach oben",
    L"Nach unten",
    L"Reihenfolge",
    L"Bitte zuerst eine DLL in der Liste auswählen.",
    L"Risiko",
    L"MOD oder DLL suchen…",
    L"Risikodetails",
    L"DLL auswählen, um die statische Analyse zu sehen.",
    L"Keine verdächtigen APIs oder Zeichenfolgen gefunden.\r\nDas ist kein Beweis für Sicherheit, nur dass keine Regel zutraf.",
    L"Analyse läuft…",
    L"%d Risikohinweise",
    L"%d DLLs, %zu Funktionen importiert",
    L"Begründung:",
    L"Nur heuristische Hinweise, kein Virenurteil; Netzwerk und dynamisches Laden sind bei MODs üblich. Bitte anhand der Quelle beurteilen.",
    L"Alle",
    L"Aktiviert",
    L"Riskant",
    L"Netzwerk",
    L"Vertrauen",
    L"Als vertrauenswürdig markieren",
    L"Vertrauen entfernen",
    L"Liste exportieren",
    L"Nicht erfasst",
    L"Verifiziert \x2713",
    L"Geändert \x26A0",
    L"MD5: %s",
    L"Komponente:",
    L"Vertrauensstatus:",
    L"(keine integrierte Beschreibung)",
    L"Als vertrauenswürdig erfasst; MD5-Basislinie gespeichert.",
    L"Aus der Vertrauensliste entfernt.",
    L"Bitte zuerst eine DLL in der Liste auswählen.",
    L"MD5 konnte nicht berechnet werden (Datei nicht lesbar).",
    L"%s (%s)",
    L"DDModLoader-Vertrauensliste",
    L"Sprache",
    L"UI-Sprache wechseln",
};

// ---------- 法语 ----------
static const LocStrings kFr = {
    L"Outil de configuration DDModLoader",
    L"Nom du MOD",
    L"Nom de la DLL",
    L"Chemin complet",
    L"Actualiser",
    L"Tout activer",
    L"Tout désactiver",
    L"Regrouper par MOD",
    L"Liste plate",
    L"Choisir le dossier du jeu",
    L"Lancer via Steam",
    L"Lancer hors ligne",
    L"Lancer la version 64 bits (win64)",
    L"Lancer la version 32 bits (win32)",
    L"Enregistrer",
    L"Configuration enregistrée dans DDModLoader.cfg.",
    L"Info",
    L"Erreur",
    L"Impossible de lancer le jeu via Steam.\nVérifiez que Steam est installé et connecté.",
    L"Exécutable hors ligne introuvable :\n%s\n\nSi seule la version Steam est installée, utilisez « Lancer via Steam ».",
    L"Échec du lancement du jeu hors ligne.",
    L"Impossible de trouver le dossier racine de Darkest Dungeon.\n\n"
    L"Cliquez sur « Choisir le dossier du jeu » pour indiquer la racine (dossier contenant _windows ou _windowsnosteam), "
    L"ou placez ce programme à proximité de la racine du jeu.",
    L"Choisir le dossier racine de Darkest Dungeon",
    L"Le dossier choisi n'est pas une racine valide :\n%s\n\n"
    L"Il doit contenir _windows\\win64\\Darkest.exe ou _windowsnosteam\\win64\\Darkest.exe.",
    L"(Inconnu)",
    L"Activer cette DLL",
    L"Désactiver cette DLL",
    L"Tout activer dans ce MOD",
    L"Tout désactiver dans ce MOD",
    L"Ajouter un dossier MOD",
    L"Retirer un dossier MOD",
    L"Choisir un dossier MOD supplémentaire (ex. dossier mods de MO2)",
    L"Le dossier choisi est invalide ou n'existe pas :\n%s",
    L"Ce dossier est déjà dans la liste.",
    L"Aucun dossier MOD supplémentaire.",
    L"Monter",
    L"Descendre",
    L"Ordre",
    L"Veuillez d'abord sélectionner une DLL dans la liste.",
    L"Risque",
    L"Rechercher un MOD ou une DLL…",
    L"Détails du risque",
    L"Sélectionnez une DLL pour voir les résultats de l'analyse statique.",
    L"Aucune API ni chaîne suspecte trouvée.\r\nCela ne prouve pas une sécurité absolue, seulement qu'aucune règle n'a été déclenchée.",
    L"Analyse en cours…",
    L"%d avertissements de risque",
    L"%d DLL et %zu fonctions importées",
    L"Éléments détectés :",
    L"Indices heuristiques statiques, pas un verdict antivirus ; réseau et chargement dynamique sont courants dans les MOD. Jugez selon la source.",
    L"Tous",
    L"Activés",
    L"Risqués",
    L"Réseau",
    L"Confiance",
    L"Marquer comme fiable",
    L"Retirer la confiance",
    L"Exporter la liste",
    L"Non enregistré",
    L"Vérifié \x2713",
    L"Modifié \x26A0",
    L"MD5 : %s",
    L"Composant :",
    L"État de confiance :",
    L"(aucune note intégrée)",
    L"Marqué comme fiable ; référence MD5 enregistrée.",
    L"Retiré de la liste de confiance.",
    L"Veuillez d'abord sélectionner une DLL dans la liste.",
    L"Impossible de calculer le MD5 (fichier illisible).",
    L"%s (%s)",
    L"Liste de confiance DDModLoader",
    L"Langue",
    L"Changer la langue de l'interface",
};

// ---------- 语言表：顺序与 LCID 主语言映射对应 ----------
struct LangDef {
    const wchar_t* code;   // 写入 ini 的稳定标识
    const wchar_t* label;  // 菜单里显示的本地名称
    const LocStrings* loc;
};
static const LangDef kLangDefs[] = {
    { L"zh", L"简体中文",   &kZh },
    { L"en", L"English",    &kEn },
    { L"ko", L"한국어",     &kKo },
    { L"ja", L"日本語",     &kJa },
    { L"de", L"Deutsch",    &kDe },
    { L"fr", L"Français",   &kFr },
};
static const int kLangCount = (int)(sizeof(kLangDefs) / sizeof(kLangDefs[0]));

static const LocStrings* g_loc = nullptr;
static int g_langIndex = 0;

// ---------- 风险文本显示本地化 ----------
// dll_risk.h 的等级/分类文本固定为中文，且扫描逻辑依赖原始分类名
//（例如"会联网"筛选比较 category）。这里只在显示时按当前语言替换，
// 不修改报告本身，避免改变判定行为。
struct RiskLocalEntry {
    const wchar_t* zh;
    const wchar_t* en;
    const wchar_t* ko;
    const wchar_t* ja;
    const wchar_t* de;
    const wchar_t* fr;
};
static const RiskLocalEntry kRiskLocal[] = {
    // 等级
    { L"高危", L"High", L"높은 위험", L"高リスク", L"Hoch", L"Élevé" },
    { L"留意", L"Warning", L"주의", L"注意", L"Warnung", L"Attention" },
    { L"提示", L"Info", L"힌트", L"ヒント", L"Hinweis", L"Info" },
    { L"无风险", L"None", L"위험 없음", L"リスクなし", L"Kein Risiko", L"Aucun risque" },
    // 分类
    { L"网络通信 / 数据传输", L"Network communication / data transfer",
      L"네트워크 통신 / 데이터 전송", L"ネットワーク通信 / データ転送",
      L"Netzwerkkommunikation / Datenübertragung", L"Communication réseau / transfert de données" },
    { L"进程注入 / 内存篡改", L"Process injection / memory tampering",
      L"프로세스 주입 / 메모리 변조", L"プロセスインジェクション / メモリ改ざん",
      L"Prozessinjektion / Speichermanipulation", L"Injection de processus / altération mémoire" },
    { L"键盘记录 / 输入钩子", L"Keylogging / input hooks",
      L"키로깅 / 입력 후크", L"キーロガー / 入力フック",
      L"Keylogger / Eingabe-Hooks", L"Enregistrement de frappe / hooks d'entrée" },
    { L"注册表 / 开机自启动", L"Registry / startup persistence",
      L"레지스트리 / 시작 시 자동 실행", L"レジストリ / 起動時自動実行",
      L"Registry / Autostart", L"Registre / démarrage automatique" },
    { L"启动外部程序", L"Launching external programs",
      L"외부 프로그램 실행", L"外部プログラムの起動",
      L"Externe Programme starten", L"Lancement de programmes externes" },
    { L"加密 / 勒索特征", L"Encryption / ransomware signatures",
      L"암호화 / 랜섬웨어 특징", L"暗号化 / ランサムウェアの特徴",
      L"Verschlüsselung / Ransomware-Merkmale", L"Chiffrement / signatures de ransomware" },
    { L"反调试 / 反分析", L"Anti-debugging / anti-analysis",
      L"안티 디버깅 / 안티 분석", L"アンチデバッグ / アンチ解析",
      L"Anti-Debugging / Anti-Analyse", L"Anti-débogage / anti-analyse" },
    { L"动态加载 / 隐藏调用", L"Dynamic loading / hidden calls",
      L"동적 로딩 / 숨겨진 호출", L"動的ロード / 隠れた呼び出し",
      L"Dynamisches Laden / versteckte Aufrufe", L"Chargement dynamique / appels masqués" },
    { L"文件读写 / 删除", L"File read/write / deletion",
      L"파일 읽기/쓰기 / 삭제", L"ファイル読み書き / 削除",
      L"Datei-Lese-/Schreibzugriff / Löschen", L"Lecture/écriture de fichiers / suppression" },
    { L"键盘 / 钩子字符串线索", L"Keyboard / hook string clues",
      L"키보드 / 후크 문자열 단서", L"キーボード / フック文字列の手がかり",
      L"Tastatur-/Hook-Zeichenfolgenhinweise", L"Clavier / indices de chaîne de hook" },
    // 扫描错误
    { L"不是有效的 PE 文件", L"Not a valid PE file",
      L"유효한 PE 파일이 아님", L"有効な PE ファイルではありません",
      L"Keine gültige PE-Datei", L"Fichier PE invalide" },
    { L"无法打开文件", L"Cannot open file",
      L"파일을 열 수 없음", L"ファイルを開けません",
      L"Datei kann nicht geöffnet werden", L"Impossible d'ouvrir le fichier" },
    { L"文件过大或长度异常", L"File too large or abnormal length",
      L"파일이 너무 크거나 길이가 비정상", L"ファイルが大きすぎるか長さが異常",
      L"Datei zu groß oder Länge ungewöhnlich", L"Fichier trop volumineux ou longueur anormale" },
    { L"读取文件失败", L"Failed to read file",
      L"파일 읽기 실패", L"ファイルの読み取りに失敗",
      L"Datei konnte nicht gelesen werden", L"Échec de lecture du fichier" },
};
static std::wstring LocalizeRiskText(const std::wstring& s) {
    const wchar_t* out = nullptr;
    for (const auto& e : kRiskLocal) {
        if (s != e.zh) continue;
        switch (g_langIndex) {
        case 1: out = e.en; break;
        case 2: out = e.ko; break;
        case 3: out = e.ja; break;
        case 4: out = e.de; break;
        case 5: out = e.fr; break;
        default: return s;
        }
        break;
    }
    return out ? out : s;  // 未收录的原样保留
}

// ---------- 与加载器保持一致的排除名单 ----------
static const std::wstring kForceLoadFolderName = L"DD Mod Lib";

static const std::vector<std::wstring> kExcludedDlls = {
    L"dbghelp.dll", L"fmod.dll", L"fmod64.dll",
    L"fmodstudio.dll", L"fmodstudio64.dll", L"sdl2.dll",
    L"glew32.dll", L"glew64.dll", L"steam_api.dll", L"steam_api64.dll",
    L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll"
};

static bool IsExcluded(const std::wstring& name) {
    std::wstring lower = name;
    for (auto& c : lower) c = towlower(c);
    for (auto& e : kExcludedDlls) if (e == lower) return true;
    return false;
}

// ---------- 数据结构 ----------
struct DllEntry {
    std::wstring modName;
    std::wstring dllName;
    std::wstring fullPath;
    std::shared_ptr<dd::common::DllRiskReport> risk;   // 懒加载，缓存共享
    std::shared_ptr<dd::common::DllTrustInfo> trust;  // 懒加载：MD5 + 信任状态 + 备注
};

// 风险扫描缓存：同一路径只扫一次。键为规范化路径。
static std::unordered_map<std::wstring, std::shared_ptr<dd::common::DllRiskReport>> g_riskCache;

// 信任名单：从游戏根目录的 DDModLoader.trust.txt 读取，用户可手工编辑。
static std::vector<dd::common::TrustEntry> g_trustList;
// 信任信息缓存：同一路径只算一次 MD5。键为规范化路径。
static std::unordered_map<std::wstring, std::shared_ptr<dd::common::DllTrustInfo>> g_trustCache;
static std::wstring g_trustPath;

static std::wstring g_gameRoot;

// ---------- 基础工具 ----------
static bool DirectoryExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static std::wstring TrimTrailingSlash(std::wstring p) {
    while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    return p;
}

static std::wstring NormalizePath(const std::wstring& path) {
    std::wstring res = path;
    std::transform(res.begin(), res.end(), res.begin(), ::towlower);
    std::replace(res.begin(), res.end(), L'/', L'\\');
    return res;
}

static const dd::common::DllRiskReport& GetRiskFor(DllEntry& e) {
    if (!e.risk) {
        const std::wstring key = NormalizePath(e.fullPath);
        auto it = g_riskCache.find(key);
        if (it != g_riskCache.end()) {
            e.risk = it->second;
        } else {
            auto report = std::make_shared<dd::common::DllRiskReport>(
                dd::common::AnalyzeDllFile(e.fullPath.c_str()));
            e.risk = report;
            g_riskCache[key] = report;
        }
    }
    return *e.risk;
}

// 信任信息：MD5 + 内置备注 + 与信任名单比对。结果缓存在条目与全局表。
static const dd::common::DllTrustInfo& GetTrustFor(DllEntry& e) {
    if (!e.trust) {
        const std::wstring key = NormalizePath(e.fullPath);
        auto it = g_trustCache.find(key);
        if (it != g_trustCache.end()) {
            e.trust = it->second;
        } else {
            auto info = std::make_shared<dd::common::DllTrustInfo>();
            info->md5 = dd::common::Md5File(e.fullPath.c_str());
            info->kind = dd::common::ClassifyTrust(g_trustList, info->md5, e.dllName);
            const auto note = dd::common::dll_trust_detail::FindNote(e.dllName);
            info->noteTitle = note.title;
            info->noteDetail = note.detail;
            e.trust = info;
            g_trustCache[key] = info;
        }
    }
    return *e.trust;
}

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

// ---------- 从 project.xml / project.json 提取 Title ----------
static std::wstring ParseTitle(const std::string& utf8) {
    size_t pos = utf8.find("Title");
    if (pos == std::string::npos) return L"";
    pos += 5;
    while (pos < utf8.size() && (utf8[pos] == ' ' || utf8[pos] == '\t')) ++pos;
    if (pos < utf8.size() && (utf8[pos] == '>' || utf8[pos] == ':')) ++pos;
    while (pos < utf8.size() && (utf8[pos] == ' ' || utf8[pos] == '\t')) ++pos;
    if (pos < utf8.size() && utf8[pos] == '"') ++pos;
    size_t start = pos;
    while (pos < utf8.size() && utf8[pos] != '<' && utf8[pos] != '"' &&
        utf8[pos] != '\r' && utf8[pos] != '\n')
        ++pos;
    if (pos == start) return L"";
    std::string title = utf8.substr(start, pos - start);

    int wlen = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), (int)title.size(), nullptr, 0);
    if (wlen <= 0) return L"";
    std::wstring w(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, title.c_str(), (int)title.size(), &w[0], wlen);
    return w;
}

static std::wstring ReadTitleFromDir(const std::wstring& dir) {
    for (auto fn : { L"project.xml", L"project.json" }) {
        std::wstring p = dir + L"\\" + fn;
        FILE* f = nullptr;
        _wfopen_s(&f, p.c_str(), L"rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        std::string buf;
        if (sz > 0 && sz < 2 * 1024 * 1024) {
            buf.resize(sz);
            fread(&buf[0], 1, sz, f);
        }
        fclose(f);
        if (!buf.empty()) {
            std::wstring t = ParseTitle(buf);
            if (!t.empty()) return t;
        }
    }
    return L"";
}

// ---------- 配置 ----------
static dd::common::DllConfig LoadConfig(const std::wstring& path) {
    dd::common::DllConfig m;
    dd::common::LoadDllConfig(path, m);
    return m;
}

static void SaveConfig(const std::wstring& path,
    const std::vector<std::pair<std::wstring, bool>>& items) {
    FILE* f = nullptr;
    _wfopen_s(&f, path.c_str(), L"w, ccs=UTF-8");
    if (!f) return;
    for (auto& [p, e] : items) fwprintf(f, L"%d|%s\n", e ? 1 : 0, p.c_str());
    fclose(f);
}

// 配置统一放在 <游戏根目录>\DDModLoader\cfg，与加载器保持一致
static std::wstring GetCfgFilePath(const wchar_t* fileName) {
    std::wstring d = g_gameRoot + L"\\DDModLoader";
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\cfg";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\" + fileName;
}

// ---------- 额外 MOD 目录（与加载器共用） ----------
// 存放于 <游戏根目录>\DDModLoader\cfg\extra_mods.cfg，每行一个绝对路径。
static std::wstring GetExtraModsCfgPath() {
    return GetCfgFilePath(L"extra_mods.cfg");
}

static std::vector<std::wstring> LoadExtraDirs() {
    std::vector<std::wstring> dirs;
    std::wstring p = GetExtraModsCfgPath();
    if (p.empty()) return dirs;
    FILE* f = nullptr;
    _wfopen_s(&f, p.c_str(), L"r, ccs=UTF-8");
    if (!f) return dirs;
    wchar_t line[4096];
    while (fgetws(line, 4096, f)) {
        std::wstring s = line;
        while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r')) s.pop_back();
        size_t b = 0;
        while (b < s.size() && (s[b] == L' ' || s[b] == L'\t')) ++b;
        s = TrimTrailingSlash(s.substr(b));
        if (!s.empty()) dirs.push_back(s);
    }
    fclose(f);
    return dirs;
}

static void SaveExtraDirs(const std::vector<std::wstring>& dirs) {
    std::wstring p = GetExtraModsCfgPath();
    if (p.empty()) return;
    FILE* f = nullptr;
    _wfopen_s(&f, p.c_str(), L"w, ccs=UTF-8");
    if (!f) return;
    for (auto& d : dirs) fwprintf(f, L"%s\n", d.c_str());
    fclose(f);
}

// ---------- 扫描 ----------
static void ScanDllsRec(const std::wstring& dir, const std::wstring& modName,
    std::vector<DllEntry>& out) {
    if (!DirectoryExists(dir)) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring full = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ScanDllsRec(full, modName, out);
        }
        else if (PathMatchSpecW(fd.cFileName, L"*.dll") && !IsExcluded(fd.cFileName)) {
            DllEntry e;
            e.dllName = fd.cFileName;
            e.fullPath = full;
            e.modName = modName;
            out.push_back(e);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void ScanModsFolder(const std::wstring& modsDir, std::vector<DllEntry>& out,
    bool skipForceLoad = false) {
    if (!DirectoryExists(modsDir)) return;

    std::wstring rootName = PathFindFileNameW(modsDir.c_str());
    if (rootName.empty()) rootName = L"mods";

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((modsDir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring full = modsDir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (skipForceLoad &&
                _wcsicmp(fd.cFileName, kForceLoadFolderName.c_str()) == 0)
                continue;
            ScanDllsRec(full, fd.cFileName, out);
        }
        else if (PathMatchSpecW(fd.cFileName, L"*.dll") && !IsExcluded(fd.cFileName)) {
            DllEntry e;
            e.dllName = fd.cFileName;
            e.fullPath = full;
            e.modName = rootName;
            out.push_back(e);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void ScanWorkshopFolder(const std::wstring& wsDir, std::vector<DllEntry>& out) {
    if (!DirectoryExists(wsDir)) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((wsDir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        std::wstring itemDir = wsDir + L"\\" + fd.cFileName;
        std::wstring modName = ReadTitleFromDir(itemDir);
        if (modName.empty()) modName = fd.cFileName;
        ScanDllsRec(itemDir, modName, out);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// ---------- 控件 ID / 菜单 ID ----------
#define IDC_LIST            1001
#define IDC_REFRESH         1002
#define IDC_SAVE            1003
#define IDC_ALL             1004
#define IDC_NONE            1005
#define IDC_CHOOSE_ROOT     1006
#define IDC_LAUNCH_STEAM    1007
#define IDC_LAUNCH_OFFLINE  1008
#define IDC_TOGGLE_GROUP    1009
#define IDC_ADD_EXTRA       1010
#define IDC_REMOVE_EXTRA    1011
#define IDC_MOVE_UP         1012
#define IDC_MOVE_DOWN       1013
#define IDC_SEARCH          1014
#define IDC_DETAIL          1015
#define IDC_FILTER_TAB      1016
#define IDC_TRUST_ADD       1020
#define IDC_TRUST_REMOVE    1021
#define IDC_TRUST_EXPORT    1022
#define IDC_LANG            1023

#define IDM_ENABLE_DLL      2001
#define IDM_DISABLE_DLL     2002
#define IDM_ENABLE_MOD      2003
#define IDM_DISABLE_MOD     2004
#define IDM_LANG_BASE       2100   // +0..5 对应 kLangDefs

static std::wstring g_configPath;
static std::vector<DllEntry> g_entries;
static std::vector<std::wstring> g_extraDirs;   // 额外 MOD 目录
static HWND g_hList = nullptr;
static HWND g_hWnd = nullptr;
static bool g_groupView = true;
static bool g_suppressGroupUpdate = false;
// 上次被玩家折叠的 MOD 分组（规范化为小写 MOD 名）。过滤/搜索会改变组 ID，
// 所以按 MOD 名而不是组 ID 记录，避免下次打开时状态错位。
static std::set<std::wstring> g_collapsedMods;
static HFONT g_hFont = nullptr;        // Segoe UI 9，现代化统一字体
static std::wstring g_searchText;   // 搜索过滤词（小写化）
static int g_filterMode = 0;        // 0=全部 1=已启用 2=有风险 3=会联网
static std::vector<int> g_rows;     // ListView 行号 -> g_entries 下标（过滤后映射）

// 名单变更后调用：重算所有条目的信任状态（MD5 可复用，但 kind 需要按新名单重判）。
static void RefreshTrustStates() {
    g_trustCache.clear();
    for (auto& e : g_entries) e.trust.reset();
}
// 勾选状态的唯一真相源（按规范化路径）。过滤切换时不会丢失未显示项的状态。
static std::unordered_map<std::wstring, bool> g_enabledState;

// 风险等级配色（浅色主题）
static COLORREF RiskColor(dd::common::RiskLevel level, bool bg) {
    using dd::common::RiskLevel;
    if (bg) {
        switch (level) {
        case RiskLevel::High:    return RGB(0xFD, 0xEC, 0xEA);
        case RiskLevel::Warning: return RGB(0xFF, 0xF4, 0xE0);
        case RiskLevel::Info:    return RGB(0xE8, 0xF1, 0xFB);
        default:                 return RGB(0xE8, 0xF5, 0xE9);
        }
    }
    switch (level) {
    case RiskLevel::High:    return RGB(0xC0, 0x39, 0x2B);
    case RiskLevel::Warning: return RGB(0xB0, 0x6A, 0x00);
    case RiskLevel::Info:    return RGB(0x28, 0x60, 0xA8);
    default:                 return RGB(0x2E, 0x7D, 0x32);
    }
}

static bool RiskHasNetwork(const dd::common::DllRiskReport& r) {
    for (const auto& f : r.findings) {
        if (f.category == L"网络通信 / 数据传输") return true;
    }
    return false;
}

static const wchar_t* TrustText(dd::common::TrustKind k) {
    switch (k) {
    case dd::common::TrustKind::Trusted: return g_loc->trustTrusted;
    case dd::common::TrustKind::Changed: return g_loc->trustChanged;
    default: return g_loc->trustUnknown;
    }
}

// ---------- 游戏根验证 ----------
static bool IsValidGameRoot(const std::wstring& p0) {
    std::wstring p = TrimTrailingSlash(p0);
    if (p.empty() || !DirectoryExists(p)) return false;
    static const wchar_t* kExeRels[] = {
        L"\\_windows\\win64\\Darkest.exe",
        L"\\_windows\\win32\\Darkest.exe",
        L"\\_windowsnosteam\\win64\\Darkest.exe",
        L"\\_windowsnosteam\\win32\\Darkest.exe",
    };
    for (auto rel : kExeRels) {
        if (FileExists(p + rel)) return true;
    }
    return false;
}

static std::wstring DeriveSteamApps(const std::wstring& gameRoot) {
    std::wstring p = TrimTrailingSlash(gameRoot);
    for (int i = 0; i < 8 && !p.empty(); ++i) {
        const wchar_t* name = PathFindFileNameW(p.c_str());
        if (name && _wcsicmp(name, L"steamapps") == 0) return p;
        PathRemoveFileSpecW(p.data());
        p.resize(wcslen(p.c_str()));
    }
    return L"";
}

static std::wstring GetWorkshopDir(const std::wstring& gameRoot) {
    std::wstring sa = DeriveSteamApps(gameRoot);
    if (sa.empty()) return L"";
    return sa + L"\\workshop\\content\\262060";
}

// ---------- 注册表 / Steam 库枚举 ----------
static std::wstring ReadRegString(HKEY root, const wchar_t* sub, const wchar_t* name) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, sub, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return L"";
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    std::wstring result;
    if (RegQueryValueExW(hKey, name, nullptr, &type, (LPBYTE)buf, &size) == ERROR_SUCCESS
        && type == REG_SZ) {
        result = buf;
    }
    RegCloseKey(hKey);
    return result;
}

static std::vector<std::string> VdfStringTokens(const std::string& s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '"') {
            ++i;
            std::string t;
            while (i < s.size() && s[i] != '"') {
                if (s[i] == '\\' && i + 1 < s.size()) { ++i; t.push_back(s[i]); }
                else t.push_back(s[i]);
                ++i;
            }
            if (i < s.size()) ++i;
            out.push_back(std::move(t));
        }
        else {
            ++i;
        }
    }
    return out;
}

static void AddUnique(std::vector<std::wstring>& v, const std::wstring& p0) {
    std::wstring p = TrimTrailingSlash(p0);
    if (p.empty()) return;
    for (auto& e : v) if (_wcsicmp(e.c_str(), p.c_str()) == 0) return;
    v.push_back(p);
}

static std::vector<std::wstring> GetSteamLibraries() {
    std::vector<std::wstring> libs;

    std::wstring steamPath = ReadRegString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    if (steamPath.empty())
        steamPath = ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath");
    if (steamPath.empty())
        steamPath = ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath");
    AddUnique(libs, steamPath);

    for (size_t li = 0; li < libs.size(); ++li) {
        std::wstring vdf = libs[li] + L"\\steamapps\\libraryfolders.vdf";
        FILE* f = nullptr;
        _wfopen_s(&f, vdf.c_str(), L"rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        std::string buf;
        if (sz > 0 && sz < 4 * 1024 * 1024) {
            buf.resize(sz);
            fread(&buf[0], 1, sz, f);
        }
        fclose(f);
        if (buf.empty()) continue;

        auto toks = VdfStringTokens(buf);

        for (size_t i = 0; i + 1 < toks.size(); ++i) {
            if (_stricmp(toks[i].c_str(), "path") == 0) {
                AddUnique(libs, Utf8ToWide(toks[i + 1]));
            }
        }
        for (size_t i = 0; i + 1 < toks.size(); ++i) {
            const std::string& k = toks[i];
            if (k.empty()) continue;
            bool numeric = true;
            for (char c : k) if (!isdigit((unsigned char)c)) { numeric = false; break; }
            if (!numeric) continue;
            const std::string& v = toks[i + 1];
            if (v.size() > 2 && isalpha((unsigned char)v[0]) && v[1] == ':') {
                AddUnique(libs, Utf8ToWide(v));
            }
        }
        break;
    }
    return libs;
}

static std::wstring AutoDetectGameRoot() {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);
    std::wstring dir = exePath;
    for (int i = 0; i < 4; ++i) {
        if (IsValidGameRoot(dir)) return dir;
        PathRemoveFileSpecW(dir.data());
        dir.resize(wcslen(dir.c_str()));
    }

    static const wchar_t* kFolderNames[] = {
        L"DarkestDungeon", L"Darkest Dungeon", L"DarkestDungeon_Windows"
    };
    for (auto& lib : GetSteamLibraries()) {
        for (auto name : kFolderNames) {
            std::wstring c = lib + L"\\steamapps\\common\\" + name;
            if (IsValidGameRoot(c)) return c;
        }
    }

    const wchar_t* common[] = {
        L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\DarkestDungeon",
        L"D:\\Program Files (x86)\\Steam\\steamapps\\common\\DarkestDungeon",
        L"E:\\Program Files (x86)\\Steam\\steamapps\\common\\DarkestDungeon",
        L"F:\\Program Files (x86)\\Steam\\steamapps\\common\\DarkestDungeon",
        L"D:\\Steam\\steamapps\\common\\DarkestDungeon",
        L"C:\\Steam\\steamapps\\common\\DarkestDungeon",
        L"E:\\Steam\\steamapps\\common\\DarkestDungeon",
        L"F:\\Steam\\steamapps\\common\\DarkestDungeon",
    };
    for (auto p : common) if (IsValidGameRoot(p)) return p;

    return L"";
}

// ---------- GUI 配置持久化 ----------
// 放在程序目录的 ini 子目录，默认安装时即 <游戏根目录>\DDModLoader\ini。
// 这个文件保存着游戏目录，所以不能靠游戏目录来定位
static std::wstring GetGuiIniPath() {
    wchar_t exeDir[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exeDir, MAX_PATH)) return L"";
    PathRemoveFileSpecW(exeDir);
    std::wstring d = std::wstring(exeDir) + L"\\ini";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\gui.ini";
}

static std::wstring LoadSavedGameRoot() {
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return L"";
    wchar_t buf[MAX_PATH * 2] = {};
    GetPrivateProfileStringW(L"Paths", L"GameRoot", L"", buf, MAX_PATH * 2, ini.c_str());
    return buf;
}

static void SaveGameRoot(const std::wstring& root) {
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return;
    WritePrivateProfileStringW(L"Paths", L"GameRoot", root.c_str(), ini.c_str());
}

static bool LoadSavedGroupView() {
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return true;
    return GetPrivateProfileIntW(L"View", L"GroupView", 1, ini.c_str()) != 0;
}

static void SaveGroupView(bool v) {
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return;
    WritePrivateProfileStringW(L"View", L"GroupView", v ? L"1" : L"0", ini.c_str());
}

// ---------- 界面语言持久化 ----------
// 语言选择是全局设置，放在 ini 的 [View] Language，值为 kLangDefs[].code。
// 未设置时按系统 UI 语言自动选择；仍无法识别则回退英文。
static int DetectLanguageFromSystem() {
    LANGID lang = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(lang)) {
    case LANG_CHINESE:  return 0;
    case LANG_KOREAN:   return 2;
    case LANG_JAPANESE: return 3;
    case LANG_GERMAN:   return 4;
    case LANG_FRENCH:   return 5;
    default:            return 1;
    }
}

static int LoadSavedLanguage() {
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return -1;
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(L"View", L"Language", L"", buf, 64, ini.c_str());
    if (!buf[0]) return -1;
    for (int i = 0; i < kLangCount; ++i) {
        if (_wcsicmp(buf, kLangDefs[i].code) == 0) return i;
    }
    return -1;
}

static void SaveLanguage(int idx) {
    if (idx < 0 || idx >= kLangCount) return;
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return;
    WritePrivateProfileStringW(L"View", L"Language", kLangDefs[idx].code, ini.c_str());
}

// ---------- 分组折叠状态持久化 ----------
// MOD 名可能含中文、空格或分号，直接写 ini 会受代码页影响；
// 这里把 UTF-16 单元编码成十六进制串（每字符 4 位），读写完全无损且可手工编辑。
static std::wstring NormModName(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& c : out) c = (wchar_t)towlower(c);
    return out;
}

static std::wstring HexEncodeModName(const std::wstring& s) {
    static const wchar_t digits[] = L"0123456789abcdef";
    std::wstring out;
    out.reserve(s.size() * 4);
    for (wchar_t ch : s) {
        unsigned int v = (unsigned int)(unsigned short)ch;
        out.push_back(digits[(v >> 12) & 0xF]);
        out.push_back(digits[(v >> 8) & 0xF]);
        out.push_back(digits[(v >> 4) & 0xF]);
        out.push_back(digits[v & 0xF]);
    }
    return out;
}

static std::wstring HexDecodeModName(const std::wstring& hex) {
    auto nibble = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    std::wstring out;
    for (size_t i = 0; i + 3 < hex.size(); i += 4) {
        int a = nibble(hex[i]), b = nibble(hex[i + 1]);
        int c = nibble(hex[i + 2]), d = nibble(hex[i + 3]);
        if (a < 0 || b < 0 || c < 0 || d < 0) return L"";
        unsigned int v = ((unsigned)a << 12) | ((unsigned)b << 8) | ((unsigned)c << 4) | (unsigned)d;
        out.push_back((wchar_t)(unsigned short)v);
    }
    return out;
}

static void LoadCollapsedGroups() {
    g_collapsedMods.clear();
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return;
    wchar_t buf[65536] = {};
    GetPrivateProfileStringW(L"View", L"CollapsedGroups", L"", buf, 65536, ini.c_str());
    std::wstring value = buf;
    size_t pos = 0;
    while (pos < value.size()) {
        size_t end = value.find(L';', pos);
        if (end == std::wstring::npos) end = value.size();
        std::wstring name = HexDecodeModName(value.substr(pos, end - pos));
        if (!name.empty()) g_collapsedMods.insert(NormModName(name));
        pos = end + 1;
    }
}

static void SaveCollapsedGroups() {
    std::wstring ini = GetGuiIniPath();
    if (ini.empty()) return;
    std::wstring value;
    for (const auto& name : g_collapsedMods) {
        if (!value.empty()) value.push_back(L';');
        value += HexEncodeModName(name);
    }
    WritePrivateProfileStringW(L"View", L"CollapsedGroups", value.c_str(), ini.c_str());
}

// ---------- 选择目录 ----------
static bool PickFolder(HWND owner, const wchar_t* title, std::wstring& out) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&dlg))))
        return false;

    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(title ? title : L"Choose folder");

    bool ok = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                out = TrimTrailingSlash(path);
                CoTaskMemFree(path);
                ok = true;
            }
            item->Release();
        }
    }
    dlg->Release();
    return ok;
}

// ---------- 组头刷新 / 整 MOD 操作 / 右键菜单 ----------
static void UpdateGroupHeaders() {
    if (!g_groupView || !g_hList) return;
    int count = ListView_GetGroupCount(g_hList);
    for (int gi = 0; gi < count; ++gi) {
        LVGROUP grp = {};
        grp.cbSize = sizeof(grp);
        grp.mask = LVGF_GROUPID;
        if (ListView_GetGroupInfoByIndex(g_hList, gi, &grp) == -1) continue;
        int groupId = grp.iGroupId;
        int startRow = groupId - 1;
        if (startRow < 0 || startRow >= (int)g_rows.size()) continue;
        const std::wstring modName = g_entries[g_rows[startRow]].modName;

        int enabled = 0, total = 0;
        for (size_t r = 0; r < g_rows.size(); ++r) {
            const DllEntry& e = g_entries[g_rows[r]];
            if (_wcsicmp(e.modName.c_str(), modName.c_str()) != 0) continue;
            ++total;
            auto it = g_enabledState.find(NormalizePath(e.fullPath));
            if (it != g_enabledState.end() && it->second) ++enabled;
        }

        wchar_t header[1024];
        swprintf_s(header, L"%s  [%d/%d]", modName.c_str(), enabled, total);

        LVGROUP g2 = {};
        g2.cbSize = sizeof(g2);
        g2.mask = LVGF_HEADER;
        g2.pszHeader = header;
        ListView_SetGroupInfo(g_hList, groupId, &g2);
    }
}

static void SetModAll(const std::wstring& modName, bool enabled) {
    g_suppressGroupUpdate = true;
    for (size_t r = 0; r < g_rows.size(); ++r) {
        DllEntry& e = g_entries[g_rows[r]];
        if (_wcsicmp(e.modName.c_str(), modName.c_str()) == 0) {
            ListView_SetCheckState(g_hList, (int)r, enabled ? TRUE : FALSE);
            g_enabledState[NormalizePath(e.fullPath)] = enabled;
        }
    }
    g_suppressGroupUpdate = false;
    UpdateGroupHeaders();
}

static int HitTestGroupHeader(HWND hList, POINT pt) {
    if (!g_groupView) return 0;
    int count = ListView_GetGroupCount(hList);
    for (int i = 0; i < count; ++i) {
        LVGROUP grp = {};
        grp.cbSize = sizeof(grp);
        grp.mask = LVGF_GROUPID;
        if (ListView_GetGroupInfoByIndex(hList, i, &grp) == -1) continue;
        RECT rc;
        if (ListView_GetGroupRect(hList, grp.iGroupId, LVGGR_HEADER, &rc)) {
            if (PtInRect(&rc, pt)) return grp.iGroupId;
        }
    }
    return 0;
}

static void ShowContextMenu(HWND hWnd, int itemIndex, int groupId) {
    std::wstring modName;
    if (itemIndex >= 0 && itemIndex < (int)g_rows.size()) {
        modName = g_entries[g_rows[itemIndex]].modName;
    }
    else if (groupId > 0) {
        int startRow = groupId - 1;
        if (startRow >= 0 && startRow < (int)g_rows.size())
            modName = g_entries[g_rows[startRow]].modName;
    }

    HMENU menu = CreatePopupMenu();
    if (itemIndex >= 0) {
        AppendMenuW(menu, MF_STRING, IDM_ENABLE_DLL, g_loc->menuEnableDll);
        AppendMenuW(menu, MF_STRING, IDM_DISABLE_DLL, g_loc->menuDisableDll);
        if (!modName.empty())
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    if (!modName.empty()) {
        AppendMenuW(menu, MF_STRING, IDM_ENABLE_MOD, g_loc->menuEnableMod);
        AppendMenuW(menu, MF_STRING, IDM_DISABLE_MOD, g_loc->menuDisableMod);
    }

    POINT pt;
    GetCursorPos(&pt);
    int cmd = TrackPopupMenu(menu,
        TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        pt.x, pt.y, 0, hWnd, nullptr);
    DestroyMenu(menu);

    switch (cmd) {
    case IDM_ENABLE_DLL:
        if (itemIndex >= 0 && itemIndex < (int)g_rows.size()) {
            ListView_SetCheckState(g_hList, itemIndex, TRUE);
            g_enabledState[NormalizePath(g_entries[g_rows[itemIndex]].fullPath)] = true;
            UpdateGroupHeaders();
        }
        break;
    case IDM_DISABLE_DLL:
        if (itemIndex >= 0 && itemIndex < (int)g_rows.size()) {
            ListView_SetCheckState(g_hList, itemIndex, FALSE);
            g_enabledState[NormalizePath(g_entries[g_rows[itemIndex]].fullPath)] = false;
            UpdateGroupHeaders();
        }
        break;
    case IDM_ENABLE_MOD:
        if (!modName.empty()) SetModAll(modName, true);
        break;
    case IDM_DISABLE_MOD:
        if (!modName.empty()) SetModAll(modName, false);
        break;
    }
}

// ---------- 列表 / 保存 / 启动 ----------
static void UpdateToggleButtonText() {
    HWND h = GetDlgItem(g_hWnd, IDC_TOGGLE_GROUP);
    if (h) SetWindowTextW(h, g_groupView ? g_loc->btnFlatView : g_loc->btnGroupView);
}

static void CountModStats(const std::wstring& modName,
    const dd::common::DllConfig& cfg,
    int& enabled, int& total)
{
    enabled = 0;
    total = 0;
    for (auto& x : g_entries) {
        if (_wcsicmp(x.modName.c_str(), modName.c_str()) != 0) continue;
        ++total;
        bool listed = false;
        if (dd::common::DllConfigEnabled(cfg, x.fullPath, listed)) ++enabled;
    }
}

static void RefreshList() {
    if (!g_hList) return;

    g_suppressGroupUpdate = true;

    ListView_DeleteAllItems(g_hList);
    ListView_RemoveAllGroups(g_hList);
    g_entries.clear();

    ScanModsFolder(g_gameRoot + L"\\mods", g_entries, true);
    for (auto& extra : g_extraDirs) ScanModsFolder(extra, g_entries);
    std::wstring ws = GetWorkshopDir(g_gameRoot);
    if (!ws.empty()) ScanWorkshopFolder(ws, g_entries);

    // 按规范化路径去重（防止 mods 与额外目录重复）
    {
        std::unordered_map<std::wstring, bool> seen;
        std::vector<DllEntry> uniq;
        uniq.reserve(g_entries.size());
        for (auto& e : g_entries) {
            std::wstring key = NormalizePath(e.fullPath);
            if (seen.count(key)) continue;
            seen[key] = true;
            uniq.push_back(std::move(e));
        }
        g_entries.swap(uniq);
    }

    // 前置目录已有同名 DLL 时，加载器不会加载其他目录的副本，这里也不列出
    {
        std::vector<DllEntry> forceLoaded;
        ScanDllsRec(g_gameRoot + L"\\mods\\" + kForceLoadFolderName, L"", forceLoaded);
        std::unordered_map<std::wstring, bool> names;
        for (auto& e : forceLoaded) names[NormalizePath(e.dllName)] = true;
        g_entries.erase(std::remove_if(g_entries.begin(), g_entries.end(),
            [&](const DllEntry& e) { return names.count(NormalizePath(e.dllName)) > 0; }),
            g_entries.end());
    }

    // 列表顺序 = cfg 行序；未在 cfg 里的（默认禁用）按 MOD/DLL 名排在末尾。
    dd::common::DllConfigOrder cfgOrder;
    dd::common::LoadDllConfigOrder(g_configPath, cfgOrder);
    std::stable_sort(g_entries.begin(), g_entries.end(),
        [&cfgOrder](const DllEntry& a, const DllEntry& b) {
            const std::size_t ia = cfgOrder.Find(a.fullPath);
            const std::size_t ib = cfgOrder.Find(b.fullPath);
            if (ia != ib) return ia < ib;
            int c = _wcsicmp(a.modName.c_str(), b.modName.c_str());
            if (c != 0) return c < 0;
            return _wcsicmp(a.dllName.c_str(), b.dllName.c_str()) < 0;
        });

    auto cfg = LoadConfig(g_configPath);

    // 初始化勾选状态真相源（cfg 行序里未列出的默认禁用）
    g_enabledState.clear();
    for (auto& e : g_entries) {
        bool listed = false;
        bool on = dd::common::DllConfigEnabled(cfg, e.fullPath, listed);
        g_enabledState[NormalizePath(e.fullPath)] = on;
    }

    // 风险扫描 + 过滤判定。风险和搜索/筛选按需计算，结果缓存在 DllEntry 里。
    auto matches = [&](DllEntry& e) -> bool {
        if (!g_searchText.empty()) {
            std::wstring hay = NormalizePath(e.modName) + L" " + NormalizePath(e.dllName) + L" " + NormalizePath(e.fullPath);
            if (hay.find(g_searchText) == std::wstring::npos) return false;
        }
        if (g_filterMode == 0) return true;
        const std::wstring key = NormalizePath(e.fullPath);
        if (g_filterMode == 1) {
            auto it = g_enabledState.find(key);
            return it != g_enabledState.end() && it->second;
        }
        const auto& r = GetRiskFor(e);
        if (g_filterMode == 2) return r.Overall() >= dd::common::RiskLevel::Warning;
        if (g_filterMode == 3) return RiskHasNetwork(r);
        return true;
    };

    ListView_EnableGroupView(g_hList, g_groupView ? TRUE : FALSE);

    g_rows.clear();
    int currentGroupId = -1;
    std::wstring currentMod;

    for (size_t i = 0; i < g_entries.size(); ++i) {
        auto& e = g_entries[i];
        if (!matches(e)) continue;

        const int row = (int)g_rows.size();
        g_rows.push_back((int)i);

        if (g_groupView &&
            (currentGroupId < 0 || _wcsicmp(e.modName.c_str(), currentMod.c_str()) != 0))
        {
            currentMod = e.modName;

            int enabled = 0, total = 0;
            CountModStats(currentMod, cfg, enabled, total);

            wchar_t header[1024];
            swprintf_s(header, L"%s  [%d/%d]", currentMod.c_str(), enabled, total);

            LVGROUP grp = {};
            grp.cbSize = sizeof(grp);
            grp.mask = LVGF_HEADER | LVGF_GROUPID | LVGF_STATE;
            grp.pszHeader = header;
            grp.iGroupId = row + 1;
            grp.stateMask = LVGS_COLLAPSIBLE | LVGS_COLLAPSED;
            grp.state = LVGS_COLLAPSIBLE;
            // 恢复玩家上次的折叠状态；没记录过的分组默认展开。
            if (g_collapsedMods.count(NormModName(currentMod))) grp.state |= LVGS_COLLAPSED;
            ListView_InsertGroup(g_hList, -1, &grp);

            currentGroupId = row + 1;
        }

        LVITEMW item = {};
        item.mask = LVIF_TEXT | (g_groupView ? LVIF_GROUPID : 0);
        item.iItem = row;
        item.iSubItem = 0;
        item.iGroupId = currentGroupId;
        item.pszText = (LPWSTR)e.modName.c_str();
        ListView_InsertItem(g_hList, &item);

        ListView_SetItemText(g_hList, row, 1, (LPWSTR)e.dllName.c_str());
        ListView_SetItemText(g_hList, row, 2, (LPWSTR)e.fullPath.c_str());
        wchar_t orderText[32];
        swprintf_s(orderText, L"%d", (int)i + 1);
        ListView_SetItemText(g_hList, row, 3, orderText);

        // 风险列：等级 + 项数（即使不过滤也扫描，供详情面板使用）
        const auto& risk = GetRiskFor(e);
        wchar_t riskText[64];
        const int level = (int)risk.Overall();
        if (risk.findings.empty()) {
            wcscpy_s(riskText, L"—");
        } else {
            const std::wstring levelText = LocalizeRiskText(dd::common::RiskLevelText(risk.Overall()));
            swprintf_s(riskText, L"%s · %d", levelText.c_str(), (int)risk.findings.size());
        }
        ListView_SetItemText(g_hList, row, 4, riskText);

        // 信任列：未记录 / 已验证 / 已变更
        const auto& trust = GetTrustFor(e);
        ListView_SetItemText(g_hList, row, 5, (LPWSTR)TrustText(trust.kind));

        bool on = g_enabledState[NormalizePath(e.fullPath)];
        ListView_SetCheckState(g_hList, row, on ? TRUE : FALSE);
    }

    g_suppressGroupUpdate = false;
    UpdateGroupHeaders();

    SetWindowTextW(g_hWnd, (std::wstring(g_loc->appTitle) + L" - " + g_gameRoot).c_str());
    UpdateToggleButtonText();
}

static void SaveConfigFromList() {
    // 按 g_entries 全量顺序保存（过滤时只显示部分行，但配置必须保留全部）。
    // 勾选状态以 ListView 为准回写到 g_enabledState，再统一落盘。
    int n = ListView_GetItemCount(g_hList);
    for (int row = 0; row < n && row < (int)g_rows.size(); ++row) {
        const int idx = g_rows[row];
        if (idx < 0 || idx >= (int)g_entries.size()) continue;
        g_enabledState[NormalizePath(g_entries[idx].fullPath)] =
            ListView_GetCheckState(g_hList, row) != FALSE;
    }
    std::vector<std::pair<std::wstring, bool>> items;
    items.reserve(g_entries.size());
    for (auto& e : g_entries) {
        items.push_back({ e.fullPath, g_enabledState[NormalizePath(e.fullPath)] });
    }
    SaveConfig(g_configPath, items);
}

// 上移/下移：把选中项与相邻项交换，并以交换后的顺序重写 cfg。
// 勾选状态在交换前按原索引取样，避免把 A 的勾选写到 B 上。
static void MoveSelected(int delta) {
    if (!g_hList) return;
    const int sel = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
    if (sel < 0) {
        MessageBoxW(g_hWnd, g_loc->msgNoSelection, g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (sel < 0 || sel >= (int)g_rows.size()) return;
    const int listTarget = sel + delta;
    if (listTarget < 0 || listTarget >= (int)g_rows.size()) return;

    // 交换的是筛选后可见列表中相邻的两项，对应 g_entries 的真实下标。
    const int idxA = g_rows[sel];
    const int idxB = g_rows[listTarget];
    // 先把 ListView 上的勾选回写真相源，避免交换后状态串行
    for (int row = 0; row < (int)g_rows.size(); ++row) {
        g_enabledState[NormalizePath(g_entries[g_rows[row]].fullPath)] =
            ListView_GetCheckState(g_hList, row) != FALSE;
    }
    std::swap(g_entries[idxA], g_entries[idxB]);

    std::vector<std::pair<std::wstring, bool>> items;
    items.reserve(g_entries.size());
    for (auto& e : g_entries) {
        items.push_back({ e.fullPath, g_enabledState[NormalizePath(e.fullPath)] });
    }
    SaveConfig(g_configPath, items);

    RefreshList();
    ListView_SetItemState(g_hList, listTarget,
        LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(g_hList, listTarget, FALSE);
}

// ---------- 风险详情面板 ----------
static void UpdateRiskDetail() {
    HWND hDetail = GetDlgItem(g_hWnd, IDC_DETAIL);
    if (!hDetail) return;
    int sel = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)g_rows.size()) {
        SendMessageW(hDetail, WM_SETTEXT, 0, (LPARAM)g_loc->detailNoSel);
        return;
    }
    DllEntry& e = g_entries[g_rows[sel]];
    const auto& r = GetRiskFor(e);
    const auto& t = GetTrustFor(e);

    std::wstring text;
    text += e.dllName + L"\r\n";
    text += e.fullPath + L"\r\n\r\n";

    // 内置组件备注 + 信任状态 + MD5（放在风险分析之前，先看"这是谁、是否可信"）
    wchar_t buf[512];
    text += g_loc->detailTrustLabel;
    text += TrustText(t.kind);
    text += L"\r\n";
    const std::wstring md5Wide = t.md5.empty() ? std::wstring(L"—") : Utf8ToWide(t.md5);
    swprintf_s(buf, g_loc->detailMd5Fmt, md5Wide.c_str());
    text += buf;
    text += L"\r\n";
    text += g_loc->detailNoteLabel;
    if (t.hasNote()) {
        text += t.noteTitle + L"\r\n";
        text += t.noteDetail + L"\r\n";
    } else {
        text += std::wstring(g_loc->noteNone) + L"\r\n";
    }
    text += L"\r\n";

    if (!r.error.empty()) {
        text += L"[" + LocalizeRiskText(r.error) + L"]\n";
    }
    swprintf_s(buf, g_loc->detailImportsFmt, (int)r.importedDlls.size(), r.importedFuncCount);
    text += buf;
    text += L"\r\n";
    swprintf_s(buf, g_loc->detailRiskCountFmt, (int)r.findings.size());
    text += buf;
    text += L"\r\n\r\n";

    if (r.findings.empty()) {
        text += g_loc->detailClean;
    } else {
        for (const auto& f : r.findings) {
            text += L"[";
            text += LocalizeRiskText(dd::common::RiskLevelText(f.level));
            text += L"] ";
            text += LocalizeRiskText(f.category);
            text += L"\n  ";
            text += g_loc->detailEvidenceLabel;
            text += L" ";
            text += f.evidence;
            text += L"\r\n";
        }
        text += L"\r\n";
        text += g_loc->disclaimer;
    }
    SendMessageW(hDetail, WM_SETTEXT, 0, (LPARAM)text.c_str());
}

// ---------- 信任名单操作 ----------
// 取当前选中的 DLL 条目；无选中返回 nullptr。
static DllEntry* SelectedEntry() {
    if (!g_hList) return nullptr;
    int sel = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)g_rows.size()) return nullptr;
    return &g_entries[g_rows[sel]];
}

static void ReloadTrustList() {
    g_trustList = dd::common::LoadTrustList(g_trustPath.c_str());
}

// 记录选中 DLL 的 MD5 为可信基线。
static void TrustAddSelected() {
    DllEntry* e = SelectedEntry();
    if (!e) {
        MessageBoxW(g_hWnd, g_loc->trustNoSel, g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto& info = GetTrustFor(*e);
    if (info.md5.empty()) {
        MessageBoxW(g_hWnd, g_loc->trustMd5Fail, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }
    // 同名同哈希已存在则不重复添加；同名不同哈希则替换（起到"重新确认版本"的作用）。
    const std::wstring lower = dd::common::dll_trust_detail::LowerWide(e->dllName);
    bool changed = false;
    for (auto it = g_trustList.begin(); it != g_trustList.end();) {
        if (it->fileName == lower) {
            if (it->md5 == info.md5) {  // 已存在且一致：仅更新备注
                if (it->note != info.noteTitle) { it->note = info.noteTitle; changed = true; }
            } else {
                it = g_trustList.erase(it);
                changed = true;
                continue;
            }
        }
        ++it;
    }
    bool needAdd = true;
    for (const auto& t : g_trustList) {
        if (t.fileName == lower && t.md5 == info.md5) { needAdd = false; break; }
    }
    if (needAdd) {
        dd::common::TrustEntry t;
        t.fileName = lower;
        t.md5 = info.md5;
        t.note = info.noteTitle;
        g_trustList.push_back(t);
        changed = true;
    }
    if (changed && !dd::common::SaveTrustList(g_trustPath.c_str(), g_trustList)) {
        MessageBoxW(g_hWnd, g_loc->trustMd5Fail, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }
    RefreshTrustStates();
    RefreshList();
    UpdateRiskDetail();
    MessageBoxW(g_hWnd, g_loc->trustSaved, g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
}

// 从信任名单移除选中 DLL。
static void TrustRemoveSelected() {
    DllEntry* e = SelectedEntry();
    if (!e) {
        MessageBoxW(g_hWnd, g_loc->trustNoSel, g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    const std::wstring lower = dd::common::dll_trust_detail::LowerWide(e->dllName);
    bool changed = false;
    for (auto it = g_trustList.begin(); it != g_trustList.end();) {
        if (it->fileName == lower) {
            it = g_trustList.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed && !dd::common::SaveTrustList(g_trustPath.c_str(), g_trustList)) {
        MessageBoxW(g_hWnd, g_loc->trustMd5Fail, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }
    RefreshTrustStates();
    RefreshList();
    UpdateRiskDetail();
    MessageBoxW(g_hWnd, g_loc->trustRemoved, g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
}

// 导出信任名单到游戏根目录的带时间戳副本，便于备份/分享给他人导入。
static void TrustExportList() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t name[MAX_PATH];
    swprintf_s(name, L"DDModLoader.trust-%04d%02d%02d-%02d%02d%02d.txt",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    const std::wstring out = g_gameRoot + L"\\" + name;
    if (dd::common::SaveTrustList(out.c_str(), g_trustList)) {
        MessageBoxW(g_hWnd, (std::wstring(g_loc->trustSaved) + L"\r\n" + out).c_str(),
            g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(g_hWnd, g_loc->trustMd5Fail, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
    }
}

// ---------- 界面语言切换 ----------
// 按语言选择合适字体：CJK 用系统自带字体，避免 Segoe UI 缺字。
static void CreateFontForLanguage() {
    const wchar_t* face = L"Segoe UI";
    if (g_langIndex == 0) face = L"Microsoft YaHei UI";       // 简体中文
    else if (g_langIndex == 2) face = L"Malgun Gothic";        // 韩语
    else if (g_langIndex == 3) face = L"Yu Gothic UI";         // 日语
    LOGFONTW lf = {};
    lf.lfHeight = -14;
    lf.lfWeight = FW_NORMAL;
    wcscpy_s(lf.lfFaceName, face);
    HFONT h = CreateFontIndirectW(&lf);
    if (h) {
        if (g_hFont) DeleteObject(g_hFont);
        g_hFont = h;
    }
}

// 语言切换后把新文案应用到所有已创建的控件与列标题。
static void ApplyLanguageToControls() {
    if (!g_hWnd) return;

    SetWindowTextW(g_hWnd, (std::wstring(g_loc->appTitle) + L" - " + g_gameRoot).c_str());

    // 列标题
    const wchar_t* headers[] = {
        g_loc->colModName, g_loc->colDllName, g_loc->colFullPath,
        g_loc->colOrder,   g_loc->colRisk,    g_loc->colTrust
    };
    for (int i = 0; i < 6; ++i) {
        LVCOLUMNW col = {};
        col.mask = LVCF_TEXT;
        col.pszText = (LPWSTR)headers[i];
        ListView_SetColumn(g_hList, i, &col);
    }

    // 按钮 / 详情 / 筛选
    struct Pair { int id; const wchar_t* text; };
    const Pair pairs[] = {
        { IDC_REFRESH,       g_loc->btnRefresh },
        { IDC_ALL,           g_loc->btnEnableAll },
        { IDC_NONE,          g_loc->btnDisableAll },
        { IDC_TOGGLE_GROUP,  g_groupView ? g_loc->btnFlatView : g_loc->btnGroupView },
        { IDC_CHOOSE_ROOT,   g_loc->btnChooseRoot },
        { IDC_ADD_EXTRA,     g_loc->btnAddExtra },
        { IDC_REMOVE_EXTRA,  g_loc->btnRemoveExtra },
        { IDC_LAUNCH_STEAM,  g_loc->btnLaunchSteam },
        { IDC_LAUNCH_OFFLINE,g_loc->btnLaunchOffline },
        { IDC_SAVE,          g_loc->btnSave },
        { IDC_MOVE_UP,       g_loc->btnMoveUp },
        { IDC_MOVE_DOWN,     g_loc->btnMoveDown },
        { IDC_TRUST_ADD,     g_loc->btnTrustAdd },
        { IDC_TRUST_REMOVE,  g_loc->btnTrustRemove },
        { IDC_TRUST_EXPORT,  g_loc->btnExportTrust },
        { IDC_LANG,          kLangDefs[g_langIndex].label },
        { IDC_FILTER_TAB + 0, g_loc->filterAll },
        { IDC_FILTER_TAB + 1, g_loc->filterEnabled },
        { IDC_FILTER_TAB + 2, g_loc->filterRisky },
        { IDC_FILTER_TAB + 3, g_loc->filterNetwork },
    };
    for (const auto& p : pairs) {
        HWND c = GetDlgItem(g_hWnd, p.id);
        if (c) SetWindowTextW(c, p.text);
    }

    CreateFontForLanguage();
    const int ids[] = { IDC_LIST, IDC_SEARCH, IDC_DETAIL, IDC_REFRESH, IDC_ALL, IDC_NONE,
        IDC_TOGGLE_GROUP, IDC_CHOOSE_ROOT, IDC_ADD_EXTRA, IDC_REMOVE_EXTRA,
        IDC_LAUNCH_STEAM, IDC_LAUNCH_OFFLINE, IDC_SAVE, IDC_MOVE_UP, IDC_MOVE_DOWN,
        IDC_TRUST_ADD, IDC_TRUST_REMOVE, IDC_TRUST_EXPORT, IDC_LANG,
        IDC_FILTER_TAB, IDC_FILTER_TAB + 1, IDC_FILTER_TAB + 2, IDC_FILTER_TAB + 3 };
    for (int id : ids) {
        HWND c = GetDlgItem(g_hWnd, id);
        if (c) SendMessageW(c, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    }

    RefreshList();
    UpdateRiskDetail();
}

static void SetLanguage(int idx) {
    if (idx < 0 || idx >= kLangCount || idx == g_langIndex) return;
    g_langIndex = idx;
    g_loc = kLangDefs[idx].loc;
    SaveLanguage(idx);
    ApplyLanguageToControls();
}

static void ShowLanguageMenu() {
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < kLangCount; ++i) {
        UINT flags = MF_STRING | (i == g_langIndex ? MF_CHECKED : 0);
        AppendMenuW(menu, flags, (UINT_PTR)(IDM_LANG_BASE + i), kLangDefs[i].label);
    }
    POINT pt;
    GetCursorPos(&pt);
    int cmd = TrackPopupMenu(menu,
        TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        pt.x, pt.y, 0, g_hWnd, nullptr);
    DestroyMenu(menu);
    if (cmd >= IDM_LANG_BASE && cmd < IDM_LANG_BASE + kLangCount) {
        SetLanguage(cmd - IDM_LANG_BASE);
    }
}

static void SaveAll() {
    SaveConfigFromList();
    MessageBoxW(g_hWnd, g_loc->msgSaved, g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
}

static void LaunchViaSteam() {
    // 从 GUI 启动即应用当前勾选状态，不必先点保存
    SaveConfigFromList();
    HINSTANCE r = ShellExecuteW(nullptr, L"open",
        L"steam://rungameid/262060", nullptr, nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) {
        MessageBoxW(g_hWnd, g_loc->msgSteamFail, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
    }
}

static bool LaunchOneOffline(const std::wstring& exe, const std::wstring& workDir) {
    HINSTANCE r = ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr,
        workDir.c_str(), SW_SHOWNORMAL);
    return (INT_PTR)r > 32;
}

static void LaunchOffline() {
    // 从 GUI 启动即应用当前勾选状态，不必先点保存
    SaveConfigFromList();
    const std::wstring exe64 = g_gameRoot + L"\\_windowsnosteam\\win64\\Darkest.exe";
    const std::wstring dir64 = g_gameRoot + L"\\_windowsnosteam\\win64";
    const std::wstring exe32 = g_gameRoot + L"\\_windowsnosteam\\win32\\Darkest.exe";
    const std::wstring dir32 = g_gameRoot + L"\\_windowsnosteam\\win32";

    const bool has64 = FileExists(exe64);
    const bool has32 = FileExists(exe32);

    if (!has64 && !has32) {
        wchar_t buf[2048];
        std::wstring shown = exe64 + L"\n  " + exe32;
        swprintf_s(buf, g_loc->msgOfflineNotFoundFmt, shown.c_str());
        MessageBoxW(g_hWnd, buf, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }

    // 只有 64 位
    if (has64 && !has32) {
        if (!LaunchOneOffline(exe64, dir64))
            MessageBoxW(g_hWnd, g_loc->msgOfflineFail,
                g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }

    // 只有 32 位
    if (!has64 && has32) {
        if (!LaunchOneOffline(exe32, dir32))
            MessageBoxW(g_hWnd, g_loc->msgOfflineFail,
                g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }

    // 两个都存在：让玩家选择
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, g_loc->menuLaunchOffline64);
    AppendMenuW(menu, MF_STRING, 2, g_loc->menuLaunchOffline32);

    POINT pt;
    GetCursorPos(&pt);
    int cmd = TrackPopupMenu(menu,
        TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        pt.x, pt.y, 0, g_hWnd, nullptr);
    DestroyMenu(menu);

    if (cmd == 0) return; // 玩家取消

    bool ok;
    if (cmd == 1) ok = LaunchOneOffline(exe64, dir64);
    else          ok = LaunchOneOffline(exe32, dir32);

    if (!ok) {
        MessageBoxW(g_hWnd, g_loc->msgOfflineFail,
            g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
    }
}

static void SetAll(BOOL state) {
    g_suppressGroupUpdate = true;
    int n = ListView_GetItemCount(g_hList);
    for (int row = 0; row < n && row < (int)g_rows.size(); ++row) {
        ListView_SetCheckState(g_hList, row, state);
        g_enabledState[NormalizePath(g_entries[g_rows[row]].fullPath)] = state != FALSE;
    }
    g_suppressGroupUpdate = false;
    UpdateGroupHeaders();
}

// 搜索框内容变化：更新过滤词并重建列表
static void OnSearchChanged(HWND hEdit) {
    wchar_t buf[512] = {};
    GetWindowTextW(hEdit, buf, 512);
    std::wstring raw = buf;
    std::transform(raw.begin(), raw.end(), raw.begin(), ::towlower);
    if (raw == g_searchText) return;
    g_searchText = raw;
    RefreshList();
}

// 筛选切换：刷新列表即可（详情面板随选中项清空）
static void SetFilterMode(int mode) {
    if (mode == g_filterMode) return;
    g_filterMode = mode;
    RefreshList();
    UpdateRiskDetail();
}

static void ApplyNewGameRoot(const std::wstring& root) {
    g_gameRoot = TrimTrailingSlash(root);
    g_configPath = GetCfgFilePath(L"DDModLoader.cfg");
    g_trustPath = g_gameRoot + L"\\DDModLoader.trust.txt";
    ReloadTrustList();
    RefreshTrustStates();
    g_extraDirs = LoadExtraDirs();
    SaveGameRoot(g_gameRoot);
    RefreshList();
}

static void OnChooseRoot() {
    std::wstring picked;
    if (!PickFolder(g_hWnd, g_loc->msgPickRootTitle, picked)) return;
    if (!IsValidGameRoot(picked)) {
        wchar_t buf[2048];
        swprintf_s(buf, g_loc->msgInvalidRootFmt, picked.c_str());
        MessageBoxW(g_hWnd, buf, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }
    ApplyNewGameRoot(picked);
}

static void OnToggleGroup() {
    g_groupView = !g_groupView;
    SaveGroupView(g_groupView);
    RefreshList();
}

// ---------- 额外 MOD 目录管理 ----------
static void OnAddExtraDir() {
    std::wstring picked;
    if (!PickFolder(g_hWnd, g_loc->msgPickExtraTitle, picked)) return;
    picked = TrimTrailingSlash(picked);

    if (!DirectoryExists(picked)) {
        wchar_t buf[2048];
        swprintf_s(buf, g_loc->msgExtraInvalidFmt, picked.c_str());
        MessageBoxW(g_hWnd, buf, g_loc->msgErrorTitle, MB_OK | MB_ICONERROR);
        return;
    }

    for (auto& d : g_extraDirs) {
        if (_wcsicmp(d.c_str(), picked.c_str()) == 0) {
            MessageBoxW(g_hWnd, g_loc->msgExtraDup,
                g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
            return;
        }
    }

    g_extraDirs.push_back(picked);
    SaveExtraDirs(g_extraDirs);
    RefreshList();
}

static void OnRemoveExtraDir() {
    if (g_extraDirs.empty()) {
        MessageBoxW(g_hWnd, g_loc->msgNoExtraDirs,
            g_loc->msgInfoTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }

    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < g_extraDirs.size(); ++i) {
        AppendMenuW(menu, MF_STRING, (UINT_PTR)(i + 1), g_extraDirs[i].c_str());
    }

    POINT pt;
    GetCursorPos(&pt);
    int cmd = TrackPopupMenu(menu,
        TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        pt.x, pt.y, 0, g_hWnd, nullptr);
    DestroyMenu(menu);

    if (cmd > 0 && (size_t)cmd <= g_extraDirs.size()) {
        g_extraDirs.erase(g_extraDirs.begin() + (cmd - 1));
        SaveExtraDirs(g_extraDirs);
        RefreshList();
    }
}

// ---------- 窗口过程 ----------
LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_CREATE: {
        g_hWnd = hWnd;

        g_hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS,
            0, 0, 0, 0, hWnd, (HMENU)IDC_LIST, nullptr, nullptr);
        ListView_SetExtendedListViewStyle(g_hList,
            LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
        // 浅色主题：列表背景白、文字深灰、选中浅蓝
        ListView_SetBkColor(g_hList, RGB(0xFF, 0xFF, 0xFF));
        ListView_SetTextBkColor(g_hList, RGB(0xFF, 0xFF, 0xFF));
        ListView_SetTextColor(g_hList, RGB(0x20, 0x24, 0x2E));

        LVCOLUMNW col = {};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = (LPWSTR)g_loc->colModName;
        col.cx = 200;
        ListView_InsertColumn(g_hList, 0, &col);
        col.pszText = (LPWSTR)g_loc->colDllName;
        col.cx = 190;
        ListView_InsertColumn(g_hList, 1, &col);
        col.pszText = (LPWSTR)g_loc->colFullPath;
        col.cx = 380;
        ListView_InsertColumn(g_hList, 2, &col);
        col.pszText = (LPWSTR)g_loc->colOrder;
        col.cx = 50;
        ListView_InsertColumn(g_hList, 3, &col);
        col.pszText = (LPWSTR)g_loc->colRisk;
        col.cx = 120;
        ListView_InsertColumn(g_hList, 4, &col);
        col.pszText = (LPWSTR)g_loc->colTrust;
        col.cx = 90;
        ListView_InsertColumn(g_hList, 5, &col);

        // 搜索框
        CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            0, 0, 0, 0, hWnd, (HMENU)IDC_SEARCH, nullptr, nullptr);
        // 风险详情面板（只读多行）
        CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_loc->detailNoSel,
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_WANTRETURN | ES_AUTOVSCROLL,
            0, 0, 0, 0, hWnd, (HMENU)IDC_DETAIL, nullptr, nullptr);

        // 筛选按钮（单选语义，用普通按钮组实现）
        CreateWindowW(L"BUTTON", g_loc->filterAll, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)(IDC_FILTER_TAB + 0), nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->filterEnabled, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)(IDC_FILTER_TAB + 1), nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->filterRisky, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)(IDC_FILTER_TAB + 2), nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->filterNetwork, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)(IDC_FILTER_TAB + 3), nullptr, nullptr);

        CreateWindowW(L"BUTTON", g_loc->btnRefresh, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_REFRESH, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnEnableAll, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_ALL, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnDisableAll, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_NONE, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnGroupView, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_TOGGLE_GROUP, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnChooseRoot, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_CHOOSE_ROOT, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnAddExtra, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_ADD_EXTRA, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnRemoveExtra, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_REMOVE_EXTRA, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnLaunchSteam, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_LAUNCH_STEAM, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnLaunchOffline, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_LAUNCH_OFFLINE, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnSave, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_SAVE, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnMoveUp, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_MOVE_UP, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnMoveDown, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_MOVE_DOWN, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnTrustAdd, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_TRUST_ADD, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnTrustRemove, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_TRUST_REMOVE, nullptr, nullptr);
        CreateWindowW(L"BUTTON", g_loc->btnExportTrust, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_TRUST_EXPORT, nullptr, nullptr);
        CreateWindowW(L"BUTTON", kLangDefs[g_langIndex].label, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hWnd, (HMENU)IDC_LANG, nullptr, nullptr);

        // 统一字体（按当前语言选字体）
        CreateFontForLanguage();
        if (g_hFont) {
            const int ids[] = { IDC_LIST, IDC_SEARCH, IDC_DETAIL, IDC_REFRESH, IDC_ALL, IDC_NONE,
                IDC_TOGGLE_GROUP, IDC_CHOOSE_ROOT, IDC_ADD_EXTRA, IDC_REMOVE_EXTRA,
                IDC_LAUNCH_STEAM, IDC_LAUNCH_OFFLINE, IDC_SAVE, IDC_MOVE_UP, IDC_MOVE_DOWN,
                IDC_TRUST_ADD, IDC_TRUST_REMOVE, IDC_TRUST_EXPORT, IDC_LANG,
                IDC_FILTER_TAB, IDC_FILTER_TAB + 1, IDC_FILTER_TAB + 2, IDC_FILTER_TAB + 3 };
            for (int id : ids) SendMessageW(GetDlgItem(hWnd, id), WM_SETFONT, (WPARAM)g_hFont, TRUE);
        }

        RefreshList();
        return 0;
    }
    case WM_SIZE: {
        RECT rc;
        GetClientRect(hWnd, &rc);
        int clientW = rc.right;
        int clientH = rc.bottom;

        // 顶部：筛选按钮 + 搜索框（y=8, h=28）
        int topY = 8, topH = 28;
        SetWindowPos(GetDlgItem(hWnd, IDC_FILTER_TAB + 0), nullptr, 10, topY, 80, topH, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_FILTER_TAB + 1), nullptr, 96, topY, 80, topH, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_FILTER_TAB + 2), nullptr, 182, topY, 80, topH, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_FILTER_TAB + 3), nullptr, 268, topY, 80, topH, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_SEARCH), nullptr, 366, topY, 300, topH, SWP_NOZORDER);
        // 语言按钮固定在顶部右侧
        int langX = clientW - 130;
        if (langX < 680) langX = 680;
        SetWindowPos(GetDlgItem(hWnd, IDC_LANG), nullptr, langX, topY, 120, topH, SWP_NOZORDER);

        // 底部三行按钮（保留全部旧功能）
        int bottomBarH = 125;
        int contentTop = topY + topH + 8;
        int contentH = clientH - bottomBarH - contentTop - 6;
        if (contentH < 120) contentH = 120;

        int detailW = 360;
        int listW = clientW - detailW - 24;
        if (listW < 300) listW = 300;

        SetWindowPos(g_hList, nullptr, 10, contentTop, listW, contentH, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_DETAIL), nullptr, 10 + listW + 8, contentTop, detailW, contentH, SWP_NOZORDER);

        int row1Y = clientH - 115;
        int row2Y = clientH - 75;
        int row3Y = clientH - 35;

        // 按钮放宽以容纳德语/法语等较长文案（窗口默认 1440 宽，空间充足）
        SetWindowPos(GetDlgItem(hWnd, IDC_REFRESH), nullptr, 10, row1Y, 110, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_ALL), nullptr, 128, row1Y, 130, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_NONE), nullptr, 266, row1Y, 130, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_TOGGLE_GROUP), nullptr, 404, row1Y, 190, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_CHOOSE_ROOT), nullptr, 602, row1Y, 200, 30, SWP_NOZORDER);

        SetWindowPos(GetDlgItem(hWnd, IDC_ADD_EXTRA), nullptr, 10, row2Y, 200, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_REMOVE_EXTRA), nullptr, 218, row2Y, 200, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_LAUNCH_STEAM), nullptr, 426, row2Y, 190, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_LAUNCH_OFFLINE), nullptr, 624, row2Y, 190, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_SAVE), nullptr, clientW - 110, row2Y, 100, 30, SWP_NOZORDER);

        SetWindowPos(GetDlgItem(hWnd, IDC_MOVE_UP), nullptr, 10, row3Y, 110, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_MOVE_DOWN), nullptr, 128, row3Y, 110, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_TRUST_ADD), nullptr, 246, row3Y, 230, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_TRUST_REMOVE), nullptr, 484, row3Y, 200, 30, SWP_NOZORDER);
        SetWindowPos(GetDlgItem(hWnd, IDC_TRUST_EXPORT), nullptr, 692, row3Y, 170, 30, SWP_NOZORDER);

        return 0;
    }
    case WM_CONTEXTMENU: {
        if ((HWND)w != g_hList) break;

        POINT pt;
        if (l == (LPARAM)-1) {
            int sel = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
            if (sel < 0) return 0;
            RECT rc;
            if (!ListView_GetItemRect(g_hList, sel, &rc, LVIR_BOUNDS)) return 0;
            pt.x = (rc.left + rc.right) / 2;
            pt.y = (rc.top + rc.bottom) / 2;
            ClientToScreen(g_hList, &pt);
        }
        else {
            GetCursorPos(&pt);
        }

        POINT client = pt;
        ScreenToClient(g_hList, &client);

        int groupId = HitTestGroupHeader(g_hList, client);
        int itemIndex = -1;
        if (groupId == 0) {
            LVHITTESTINFO hit = {};
            hit.pt = client;
            int idx = ListView_HitTest(g_hList, &hit);
            if (idx >= 0) itemIndex = idx;
        }
        if (itemIndex < 0 && groupId == 0) break;

        ShowContextMenu(hWnd, itemIndex, groupId);
        return 0;
    }
    case WM_NOTIFY: {
        LPNMHDR hdr = (LPNMHDR)l;
        // 玩家点击分组头折叠/展开时记录状态。过滤/搜索重建列表时不落盘，
        // 避免把程序自己设置的状态误当成玩家操作。
        if (hdr->idFrom == IDC_LIST && hdr->code == (UINT)DD_LVN_GROUPINFO) {
            if (!g_suppressGroupUpdate) {
                const NMLVGROUP_DD* ng = (const NMLVGROUP_DD*)l;
                const int groupId = ng->iGroupId;
                if (groupId > 0 && groupId <= (int)g_rows.size()) {
                    const std::wstring modName = g_entries[g_rows[groupId - 1]].modName;
                    const std::wstring key = NormModName(modName);
                    if (ng->uNewState & LVGS_COLLAPSED) {
                        if (g_collapsedMods.insert(key).second) SaveCollapsedGroups();
                    } else {
                        if (g_collapsedMods.erase(key) != 0) SaveCollapsedGroups();
                    }
                }
            }
            return 0;
        }
        if (hdr->idFrom == IDC_LIST && hdr->code == LVN_ITEMCHANGED) {
            LPNMLISTVIEW nv = (LPNMLISTVIEW)l;
            const DWORD stateDiff = nv->uOldState ^ nv->uNewState;
            const bool checkChanged = (nv->uChanged & LVIF_STATE) && (stateDiff & LVIS_STATEIMAGEMASK);
            const bool selChanged = (nv->uChanged & LVIF_STATE) && (stateDiff & LVIS_SELECTED);
            if (checkChanged && !g_suppressGroupUpdate && nv->iItem >= 0 && nv->iItem < (int)g_rows.size()) {
                const int idx = g_rows[nv->iItem];
                const bool on = ListView_GetCheckState(g_hList, nv->iItem) != FALSE;
                g_enabledState[NormalizePath(g_entries[idx].fullPath)] = on;
                UpdateGroupHeaders();
            }
            if (selChanged) UpdateRiskDetail();
            return 0;
        }
        // 风险列按等级着色。普通窗口（非对话框）的 NM_CUSTOMDRAW 直接返回 CDRF_ 值。
        if (hdr->idFrom == IDC_LIST && hdr->code == NM_CUSTOMDRAW) {
            LPNMLVCUSTOMDRAW cd = (LPNMLVCUSTOMDRAW)l;
            switch (cd->nmcd.dwDrawStage) {
            case CDDS_PREPAINT:
                return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT:
                return CDRF_NOTIFYSUBITEMDRAW;
            case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
                if (cd->iSubItem == 4) {
                    const int row = (int)cd->nmcd.dwItemSpec;
                    if (row >= 0 && row < (int)g_rows.size()) {
                        const auto& r = GetRiskFor(g_entries[g_rows[row]]);
                        cd->clrTextBk = RiskColor(r.Overall(), true);
                        cd->clrText = RiskColor(r.Overall(), false);
                    }
                } else if (cd->iSubItem == 5) {
                    const int row = (int)cd->nmcd.dwItemSpec;
                    if (row >= 0 && row < (int)g_rows.size()) {
                        const auto kind = GetTrustFor(g_entries[g_rows[row]]).kind;
                        if (kind == dd::common::TrustKind::Changed) {
                            cd->clrTextBk = RGB(0xFD, 0xEC, 0xEA);
                            cd->clrText = RGB(0xC0, 0x39, 0x2B);
                        } else if (kind == dd::common::TrustKind::Trusted) {
                            cd->clrTextBk = RGB(0xE8, 0xF5, 0xE9);
                            cd->clrText = RGB(0x2E, 0x7D, 0x32);
                        }
                    }
                }
                return CDRF_NEWFONT;
            }
        }
        break;
    }
    case WM_COMMAND: {
        const int id = LOWORD(w);
        const int code = HIWORD(w);
        if (id == IDC_SEARCH && code == EN_CHANGE) {
            OnSearchChanged((HWND)l);
            return 0;
        }
        if (id >= IDC_FILTER_TAB && id < IDC_FILTER_TAB + 4 && code == BN_CLICKED) {
            SetFilterMode(id - IDC_FILTER_TAB);
            return 0;
        }
        switch (id) {
        case IDC_REFRESH:        RefreshList(); break;
        case IDC_SAVE:           SaveAll();     break;
        case IDC_ALL:            SetAll(TRUE);  break;
        case IDC_NONE:           SetAll(FALSE); break;
        case IDC_TOGGLE_GROUP:   OnToggleGroup(); break;
        case IDC_CHOOSE_ROOT:    OnChooseRoot(); break;
        case IDC_ADD_EXTRA:      OnAddExtraDir(); break;
        case IDC_REMOVE_EXTRA:   OnRemoveExtraDir(); break;
        case IDC_LAUNCH_STEAM:   LaunchViaSteam(); break;
        case IDC_LAUNCH_OFFLINE: LaunchOffline();  break;
        case IDC_MOVE_UP:        MoveSelected(-1); break;
        case IDC_MOVE_DOWN:      MoveSelected(1);  break;
        case IDC_TRUST_ADD:      TrustAddSelected();    break;
        case IDC_TRUST_REMOVE:   TrustRemoveSelected(); break;
        case IDC_TRUST_EXPORT:   TrustExportList();     break;
        case IDC_LANG:           ShowLanguageMenu();    break;
        }
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, w, l);
}

// ---------- 入口 ----------
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int nCmdShow) {
    g_langIndex = LoadSavedLanguage();
    if (g_langIndex < 0) g_langIndex = DetectLanguageFromSystem();
    if (g_langIndex < 0 || g_langIndex >= kLangCount) g_langIndex = 1; // 兜底英文
    g_loc = kLangDefs[g_langIndex].loc;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    if (lpCmdLine && *lpCmdLine) {
        std::wstring arg = lpCmdLine;
        if (arg.size() >= 2 && arg.front() == L'"' && arg.back() == L'"')
            arg = arg.substr(1, arg.size() - 2);
        arg = TrimTrailingSlash(arg);
        if (IsValidGameRoot(arg)) g_gameRoot = arg;
    }

    if (g_gameRoot.empty()) {
        std::wstring saved = LoadSavedGameRoot();
        if (IsValidGameRoot(saved)) g_gameRoot = TrimTrailingSlash(saved);
    }

    if (g_gameRoot.empty()) {
        g_gameRoot = AutoDetectGameRoot();
    }

    if (g_gameRoot.empty()) {
        std::wstring picked;
        if (PickFolder(nullptr, g_loc->msgPickRootTitle, picked) && IsValidGameRoot(picked)) {
            g_gameRoot = picked;
        }
        else {
            MessageBoxW(nullptr, g_loc->msgNoGameRoot, g_loc->appTitle, MB_OK | MB_ICONERROR);
            CoUninitialize();
            return 1;
        }
    }

    g_gameRoot = TrimTrailingSlash(g_gameRoot);
    g_configPath = GetCfgFilePath(L"DDModLoader.cfg");
    g_trustPath = g_gameRoot + L"\\DDModLoader.trust.txt";
    ReloadTrustList();
    g_extraDirs = LoadExtraDirs();
    SaveGameRoot(g_gameRoot);
    g_groupView = LoadSavedGroupView();
    LoadCollapsedGroups();

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)CreateSolidBrush(RGB(0xF5, 0xF6, 0xF8));  // 浅色现代化背景
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_DDMODLOADERGUI));
    wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_SMALL));
    wc.lpszClassName = L"DDModLoaderConfig";
    RegisterClassExW(&wc);

    g_hWnd = CreateWindowExW(0, L"DDModLoaderConfig", g_loc->appTitle,
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1440, 780,
        nullptr, nullptr, hInst, nullptr);
    // 显式设置窗口图标，保证标题栏、任务栏和 Alt+Tab 都显示应用图标
    SendMessageW(g_hWnd, WM_SETICON, ICON_BIG, (LPARAM)wc.hIcon);
    SendMessageW(g_hWnd, WM_SETICON, ICON_SMALL, (LPARAM)wc.hIconSm);

    ShowWindow(g_hWnd, nCmdShow);
    UpdateWindow(g_hWnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return 0;
}