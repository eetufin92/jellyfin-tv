#include "LosslessScalingController.hpp"
#include "../core/AppConfig.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStringList>
#include <QXmlStreamReader>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#endif

namespace {

#ifdef Q_OS_WIN
unsigned short parseVirtualKey(const QString &keyName)
{
    const QString k = keyName.trimmed();
    if (k.isEmpty() || k.compare(QStringLiteral("None"), Qt::CaseInsensitive) == 0) {
        return 0;
    }
    if (k.size() == 1) {
        const QChar c = k.at(0).toUpper();
        if (c >= QLatin1Char('A') && c <= QLatin1Char('Z')) {
            return static_cast<unsigned short>(c.unicode());
        }
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9')) {
            return static_cast<unsigned short>(c.unicode());
        }
    }
    if (k.size() == 2 && k.at(0).toUpper() == QLatin1Char('D') && k.at(1).isDigit()) {
        return static_cast<unsigned short>(k.at(1).unicode());
    }
    const QString low = k.toLower();
    if (low.startsWith(QLatin1Char('f'))) {
        bool ok = false;
        const int fnum = low.mid(1).toInt(&ok);
        if (ok && fnum >= 1 && fnum <= 24) {
            return static_cast<unsigned short>(VK_F1 + (fnum - 1));
        }
    }
    if (low == QStringLiteral("space")) return VK_SPACE;
    if (low == QStringLiteral("tab")) return VK_TAB;
    if (low == QStringLiteral("return") || low == QStringLiteral("enter")) return VK_RETURN;
    if (low == QStringLiteral("insert")) return VK_INSERT;
    if (low == QStringLiteral("delete")) return VK_DELETE;
    if (low == QStringLiteral("home")) return VK_HOME;
    if (low == QStringLiteral("end")) return VK_END;
    if (low == QStringLiteral("pageup") || low == QStringLiteral("prior")) return VK_PRIOR;
    if (low == QStringLiteral("pagedown") || low == QStringLiteral("next")) return VK_NEXT;
    if (low == QStringLiteral("oemtilde")) return VK_OEM_3;
    return 0;
}

QString formatVkLabel(unsigned short vk)
{
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        return QString(QChar(vk));
    }
    if (vk >= VK_F1 && vk <= VK_F24) {
        return QStringLiteral("F%1").arg(vk - VK_F1 + 1);
    }
    switch (vk) {
    case VK_SPACE: return QStringLiteral("Space");
    case VK_TAB: return QStringLiteral("Tab");
    case VK_INSERT: return QStringLiteral("Insert");
    case VK_DELETE: return QStringLiteral("Delete");
    case VK_HOME: return QStringLiteral("Home");
    case VK_END: return QStringLiteral("End");
    case VK_PRIOR: return QStringLiteral("PgUp");
    case VK_NEXT: return QStringLiteral("PgDn");
    default: return QStringLiteral("Key");
    }
}

QStringList findSteamLibraryPaths()
{
    QStringList steamRoots;
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QSettings::NativeFormat);
    const QString regPath = reg.value(QStringLiteral("SteamPath")).toString();
    if (!regPath.isEmpty()) {
        steamRoots.append(QDir::fromNativeSeparators(regPath));
    }
    const QString pf86 = qEnvironmentVariable("ProgramFiles(x86)");
    if (!pf86.isEmpty()) {
        steamRoots.append(QDir::fromNativeSeparators(pf86) + QStringLiteral("/Steam"));
    }
    const QString pf = qEnvironmentVariable("ProgramFiles");
    if (!pf.isEmpty()) {
        steamRoots.append(QDir::fromNativeSeparators(pf) + QStringLiteral("/Steam"));
    }

    QStringList libs;
    for (const QString &root : steamRoots) {
        if (QDir(root).exists() && !libs.contains(root, Qt::CaseInsensitive)) {
            libs.append(root);
        }
        QFile vdf(root + QStringLiteral("/steamapps/libraryfolders.vdf"));
        if (vdf.open(QIODevice::ReadOnly)) {
            const QString content = QString::fromUtf8(vdf.readAll());
            static const QRegularExpression re(QStringLiteral(R"re("path"\s*"([^"]+)")re"));
            auto it = re.globalMatch(content);
            while (it.hasNext()) {
                const QString p = QDir::fromNativeSeparators(it.next().captured(1).replace(QStringLiteral("\\\\"), QStringLiteral("/")));
                if (!p.isEmpty() && !libs.contains(p, Qt::CaseInsensitive)) {
                    libs.append(p);
                }
            }
        }
    }
    return libs;
}
#endif

} // namespace

LosslessScalingController::LosslessScalingController(AppConfig *config, QObject *parent)
    : QObject(parent)
    , m_config(config)
{
    m_toggleTimer.setSingleShot(true);
    connect(&m_toggleTimer, &QTimer::timeout, this, [this]() {
        applyToggle(m_desiredActive);
    });

    if (m_config) {
        connect(m_config, &AppConfig::configChanged, this, [this]() {
            if (m_active && m_config->losslessScalingMode() != QStringLiteral("auto")) {
                setPlaybackActive(false);
            }
            Q_EMIT stateChanged();
        });
    }

    refresh();
}

LosslessScalingController::~LosslessScalingController()
{
    if (m_active) {
        triggerHotkey();
        m_active = false;
    }
}

bool LosslessScalingController::useBorderlessWindow() const
{
#ifdef Q_OS_WIN
    return m_installed && m_config && m_config->losslessScalingMode() != QStringLiteral("off");
#else
    return false;
#endif
}

QString LosslessScalingController::statusText() const
{
    if (!m_installed) {
        return QStringLiteral("Not installed");
    }
    if (m_active) {
        return QStringLiteral("Active for playback (%1)").arg(m_hotkeyText);
    }
    if (m_running) {
        return QStringLiteral("Detected (%1) • Running").arg(m_hotkeyText);
    }
    return QStringLiteral("Detected (%1)").arg(m_hotkeyText);
}

void LosslessScalingController::refresh()
{
#ifdef Q_OS_WIN
    m_exePath.clear();
    m_modifierVks = {VK_CONTROL, VK_MENU};
    m_keyVk = 'S';
    m_hotkeyText = QStringLiteral("Ctrl+Alt+S");

    QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (localAppData.isEmpty()) {
        localAppData = QDir::homePath() + QStringLiteral("/AppData/Local");
    }
    const QString settingsXml = QDir::fromNativeSeparators(localAppData) + QStringLiteral("/Lossless Scaling/Settings.xml");
    const bool hasSettings = QFileInfo::exists(settingsXml);
    if (hasSettings) {
        parseHotkeySettings(settingsXml);
    }

    QStringList exeCandidates;
    for (const QString &lib : findSteamLibraryPaths()) {
        exeCandidates.append(lib + QStringLiteral("/steamapps/common/Lossless Scaling/LosslessScaling.exe"));
    }
    exeCandidates.append(QDir::fromNativeSeparators(localAppData) + QStringLiteral("/Programs/Lossless Scaling/LosslessScaling.exe"));
    const QString pf = qEnvironmentVariable("ProgramFiles");
    if (!pf.isEmpty()) {
        exeCandidates.append(QDir::fromNativeSeparators(pf) + QStringLiteral("/Lossless Scaling/LosslessScaling.exe"));
    }
    const QString pf86 = qEnvironmentVariable("ProgramFiles(x86)");
    if (!pf86.isEmpty()) {
        exeCandidates.append(QDir::fromNativeSeparators(pf86) + QStringLiteral("/Lossless Scaling/LosslessScaling.exe"));
    }

    for (const QString &cand : exeCandidates) {
        if (QFileInfo::exists(cand)) {
            m_exePath = cand;
            break;
        }
    }

    m_running = isProcessRunning();
    m_installed = hasSettings || !m_exePath.isEmpty() || m_running;
    Q_EMIT stateChanged();
#else
    m_installed = false;
    m_running = false;
#endif
}

void LosslessScalingController::parseHotkeySettings(const QString &settingsXmlPath)
{
#ifdef Q_OS_WIN
    QFile f(settingsXmlPath);
    if (!f.open(QIODevice::ReadOnly)) return;

    QString hotkeyStr;
    QString modStr;
    QXmlStreamReader xml(&f);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto name = xml.name();
            if (name == QLatin1String("Hotkey")) {
                hotkeyStr = xml.readElementText().trimmed();
            } else if (name == QLatin1String("HotkeyModifierKeys")) {
                modStr = xml.readElementText().trimmed();
            }
        }
    }

    const unsigned short vk = parseVirtualKey(hotkeyStr);
    if (vk == 0) {
        return; // Keep default Ctrl+Alt+S when unset/None
    }

    QVector<unsigned short> mods;
    QStringList labels;
    const QStringList parts = modStr.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString low = part.toLower();
        if (low == QStringLiteral("control") || low == QStringLiteral("ctrl")) {
            mods.append(VK_CONTROL);
            labels.append(QStringLiteral("Ctrl"));
        } else if (low == QStringLiteral("alt")) {
            mods.append(VK_MENU);
            labels.append(QStringLiteral("Alt"));
        } else if (low == QStringLiteral("shift")) {
            mods.append(VK_SHIFT);
            labels.append(QStringLiteral("Shift"));
        } else if (low == QStringLiteral("win") || low == QStringLiteral("lwin") || low == QStringLiteral("windows")) {
            mods.append(VK_LWIN);
            labels.append(QStringLiteral("Win"));
        }
    }

    m_modifierVks = mods;
    m_keyVk = vk;
    labels.append(formatVkLabel(vk));
    m_hotkeyText = labels.join(QLatin1Char('+'));
#else
    Q_UNUSED(settingsXmlPath)
#endif
}

bool LosslessScalingController::isProcessRunning() const
{
#ifdef Q_OS_WIN
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (QString::fromWCharArray(pe.szExeFile).compare(QStringLiteral("LosslessScaling.exe"), Qt::CaseInsensitive) == 0) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
#else
    return false;
#endif
}

bool LosslessScalingController::ensureLaunched()
{
#ifdef Q_OS_WIN
    m_running = isProcessRunning();
    if (m_running) return true;
    if (m_exePath.isEmpty()) return false;

    const QString nativeExe = QDir::toNativeSeparators(m_exePath);
    const QString nativeDir = QDir::toNativeSeparators(QFileInfo(m_exePath).absolutePath());
    HINSTANCE res = ShellExecuteW(nullptr,
                                  L"open",
                                  reinterpret_cast<LPCWSTR>(nativeExe.utf16()),
                                  nullptr,
                                  reinterpret_cast<LPCWSTR>(nativeDir.utf16()),
                                  SW_SHOWMINNOACTIVE);
    if (reinterpret_cast<INT_PTR>(res) > 32) {
        m_running = true;
        Q_EMIT stateChanged();
        return true;
    }
    return false;
#else
    return false;
#endif
}

bool LosslessScalingController::triggerHotkey()
{
#ifdef Q_OS_WIN
    if (!isProcessRunning() || m_keyVk == 0) {
        return false;
    }

    // Only trigger when jellyfin-tv owns the foreground window so we never hook another app
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid != GetCurrentProcessId()) {
        return false;
    }

    QVector<INPUT> inputs;
    inputs.reserve(m_modifierVks.size() * 2 + 2);
    for (unsigned short mod : m_modifierVks) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = mod;
        inputs.append(in);
    }
    {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = m_keyVk;
        inputs.append(in);
    }
    {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = m_keyVk;
        in.ki.dwFlags = KEYEVENTF_KEYUP;
        inputs.append(in);
    }
    for (int i = m_modifierVks.size() - 1; i >= 0; --i) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = m_modifierVks.at(i);
        in.ki.dwFlags = KEYEVENTF_KEYUP;
        inputs.append(in);
    }

    return SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT)) == static_cast<UINT>(inputs.size());
#else
    return false;
#endif
}

void LosslessScalingController::setPlaybackActive(bool playing)
{
#ifdef Q_OS_WIN
    if (!m_installed || !m_config || m_config->losslessScalingMode() != QStringLiteral("auto")) {
        m_desiredActive = false;
        m_toggleTimer.stop();
        if (m_active) {
            applyToggle(false);
        }
        return;
    }

    m_desiredActive = playing;
    if (playing == m_active) {
        m_toggleTimer.stop();
        return;
    }

    if (playing) {
        const bool wasRunning = isProcessRunning();
        if (!wasRunning && !ensureLaunched()) {
            return;
        }
        m_toggleTimer.start(wasRunning ? 200 : 1500);
    } else {
        m_toggleTimer.start(50);
    }
#else
    Q_UNUSED(playing)
#endif
}

void LosslessScalingController::applyToggle(bool desiredActive)
{
#ifdef Q_OS_WIN
    if (desiredActive == m_active) return;
    if (triggerHotkey()) {
        m_active = desiredActive;
        m_running = isProcessRunning();
        Q_EMIT stateChanged();
    }
#else
    Q_UNUSED(desiredActive)
#endif
}
