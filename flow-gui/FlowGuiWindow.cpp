/*
  Copyright (C) 2026 SINTEF Digital, Mathematics & Cybernetics

  FlowGuiWindow implementation. Part of the opm_flow_windows harness;
  GPL v3+ (see repository LICENSE).
*/
#include "FlowGuiWindow.h"
#ifdef FLOWGUI_HAVE_SUMMARY
  #include "SummaryPlotWidget.h"
#endif
#ifdef FLOWGUI_HAVE_3D
  #include "Viewer3D.h"
#endif
#include "CasePath.h"
#include "DeckEditor.h"
#ifdef FLOWGUI_HAVE_DECKMODEL
#include "DeckModel.h"
#endif
#ifdef FLOWGUI_HAVE_SUMMARY
#include "RestartCompare.h"
#endif
#include "GuiPaths.h"

#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QColor>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHash>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QShortcut>
#include <QMessageBox>
#include <QMimeData>
#include <QSaveFile>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextCursor>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#if !defined(Q_OS_WIN)
  #include <signal.h>
  #include <unistd.h>
#else
  #include <windows.h>
#endif

// Exempt a spawned simulator process from Windows power throttling
// ("EcoQoS"): Windows clocks background processes down substantially on
// modern laptops (a serial Norne measured 1.6x slower than the same binary
// with the exemption). This reaches the direct child (serial flow, or
// mpiexec); newer flow builds also request the exemption themselves, which
// covers the smpd-spawned MPI ranks. No-op on other platforms.
static void exemptFromPowerThrottling(qint64 pid)
{
#if defined(Q_OS_WIN)
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, DWORD(pid));
    if (!h) return;
    PROCESS_POWER_THROTTLING_STATE s{};
    s.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    s.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    s.StateMask = 0;   // never throttle this process
    SetProcessInformation(h, ProcessPowerThrottling, &s, sizeof(s));
    CloseHandle(h);
#else
    Q_UNUSED(pid);
#endif
}

static const char* kAppName = "flow-gui";
// The fixed entries at the top of the simulator box; the builds used before
// follow them. An empty box means auto too.
static const char* kSimAuto     = "(auto: flow, or flow_comp for a compositional deck)";
static const char* kSimFlow     = "(the shipped flow, for every deck)";
static const char* kSimFlowComp = "(the shipped flow_comp, for every deck)";
// The one fixed entry of versions before flow_comp; read as auto.
static const char* kSimLegacy   = "(the flow shipped with the GUI)";
static const char* kVersion = FLOWGUI_VERSION;

namespace {
enum Col { ColDeck = 0, ColSim, ColStatus, ColProgress, ColElapsed, ColEta, ColCount };

// Where a run writes when the output is left "next to deck". The rank count is
// part of the name because runs at different ranks otherwise share a folder and
// the later one overwrites the earlier - which is exactly the pair being kept
// when a parallel run is checked against a serial one. One rank keeps the plain
// name, so output already on disk is still found where it was.
QString defaultRunDir(const QFileInfo& deck, int ranks)
{
    const QString base = deck.absolutePath() + '/' + deck.completeBaseName()
                       + QStringLiteral("_run");
    return ranks > 1 ? base + QStringLiteral("_np%1").arg(ranks) : base;
}

QString fmtDuration(qint64 ms)
{
    const qint64 s = ms / 1000;
    return QStringLiteral("%1:%2:%3")
        .arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(s % 60, 2, 10, QLatin1Char('0'));
}

// The session state is the same JSON the project file carries, stored in the
// settings as text: readable with a text editor, and one key per section
// instead of a key per control.
template <class T> QString settingFromJson(const T& j)
{
    return QString::fromUtf8(QJsonDocument(j).toJson(QJsonDocument::Compact));
}

QJsonObject jsonFromSetting(const QVariant& v)
{
    return QJsonDocument::fromJson(v.toString().toUtf8()).object();
}

QJsonArray jsonArrayFromSetting(const QVariant& v)
{
    return QJsonDocument::fromJson(v.toString().toUtf8()).array();
}
} // namespace

namespace {
bool isFixedSimEntry(const QString& text)
{
    return text == QLatin1String(kSimAuto) || text == QLatin1String(kSimFlow)
        || text == QLatin1String(kSimFlowComp) || text == QLatin1String(kSimLegacy);
}
} // namespace

// Which of the box's choices is showing. An empty box is auto, and so is the
// one fixed entry older versions had (it ran the shipped flow, which is what
// auto does for every deck those versions could run).
FlowGuiWindow::SimMode FlowGuiWindow::simulatorMode() const
{
    if (!simBox_) return SimMode::Auto;
    const QString text = simBox_->currentText().trimmed();
    if (text.isEmpty() || text == QLatin1String(kSimAuto)
        || text == QLatin1String(kSimLegacy))   return SimMode::Auto;
    if (text == QLatin1String(kSimFlow))        return SimMode::Flow;
    if (text == QLatin1String(kSimFlowComp))    return SimMode::FlowComp;
    return SimMode::Custom;
}

QString FlowGuiWindow::simModeKey(SimMode mode)
{
    switch (mode) {
    case SimMode::Flow:     return QStringLiteral("flow");
    case SimMode::FlowComp: return QStringLiteral("flow_comp");
    case SimMode::Custom:   return QStringLiteral("custom");
    case SimMode::Auto:     break;
    }
    return QStringLiteral("auto");
}

FlowGuiWindow::SimMode FlowGuiWindow::simModeFromKey(const QString& key, const QString& custom)
{
    if (key == QLatin1String("flow"))      return SimMode::Flow;
    if (key == QLatin1String("flow_comp")) return SimMode::FlowComp;
    if (key == QLatin1String("auto"))      return SimMode::Auto;
    return custom.trimmed().isEmpty() ? SimMode::Auto : SimMode::Custom;
}

// The build of one's own the box names; empty for the fixed entries.
QString FlowGuiWindow::currentSimulator() const
{
    return simulatorMode() == SimMode::Custom ? simBox_->currentText().trimmed()
                                              : QString();
}

// The builds used before, most recent first (the fixed entries are not builds).
QStringList FlowGuiWindow::simulators() const
{
    QStringList list;
    if (!simBox_) return list;
    for (int i = 0; i < simBox_->count(); ++i) {
        const QString p = simBox_->itemText(i).trimmed();
        if (!p.isEmpty() && !isFixedSimEntry(p)) list << p;
    }
    return list;
}

void FlowGuiWindow::setSimulators(const QStringList& list, const QString& current,
                                  SimMode mode)
{
    if (!simBox_) return;
    const QSignalBlocker block(simBox_);
    simBox_->clear();
    simBox_->addItem(QLatin1String(kSimAuto));
    simBox_->addItem(QLatin1String(kSimFlow));
    simBox_->addItem(QLatin1String(kSimFlowComp));
    for (const QString& p : list)
        if (!p.trimmed().isEmpty() && !isFixedSimEntry(p.trimmed()))
            simBox_->addItem(QDir::toNativeSeparators(p));
    if (mode == SimMode::Custom && !current.trimmed().isEmpty())
        simBox_->setCurrentText(QDir::toNativeSeparators(current));
    else
        simBox_->setCurrentIndex(mode == SimMode::Flow     ? 1
                               : mode == SimMode::FlowComp ? 2 : 0);
}

// Put a build at the top of the list, so the two or three being compared stay
// within reach however long the session runs.
void FlowGuiWindow::rememberSimulator(const QString& path)
{
    const QString p = QDir::toNativeSeparators(path.trimmed());
    if (p.isEmpty() || isFixedSimEntry(p)) return;
    QStringList list = simulators();
    list.removeAll(p);
    list.prepend(p);
    while (list.size() > 10) list.removeLast();
    setSimulators(list, p, SimMode::Custom);
}

namespace {

// A path says WHICH build will run; only a date says whether it is still the
// source you think you are testing, and with a list of builds to switch
// between the stale one looks exactly like the fresh one. The date comes from
// the file itself rather than a stamp compiled in: that needs no cooperation
// from the thing being measured, so it works for a flow built elsewhere.
//
// Past this, a build is old enough to be worth a second look before trusting
// a result that came out of it.
constexpr qint64 kStaleDays = 30;

const char* kRed   = "#b31f1f";   // missing
const char* kAmber = "#a8500d";   // worth a second look
const char* kGrey  = "#555b61";

QString builtText(const QDateTime& built)
{
    return QStringLiteral("built %1  (%2)")
        .arg(built.toString(QStringLiteral("yyyy-MM-dd HH:mm")), flowgui::ageText(built));
}

// A compositional build by its name: flow_comp, or flowexp_comp from the
// experimental tree.
bool isCompositionalExe(const QString& baseName)
{
    const QString n = baseName.toLower();
    return n.startsWith(QLatin1String("flow_comp"))
        || n.startsWith(QLatin1String("flowexp_comp"));
}

} // namespace

void FlowGuiWindow::updateSimulatorAge()
{
    if (!simAge_) return;
    // The builds the box's choice can start: both shipped simulators for
    // auto, else the one.
    QList<std::pair<QString, QString>> exes;          // name, path
    const auto shipped = [](const char* n) {
        const QString name = QLatin1String(n);
        return std::pair<QString, QString>(name, findSimulatorExe(name));
    };
    switch (simulatorMode()) {
    case SimMode::Auto:     exes = { shipped("flow"), shipped("flow_comp") }; break;
    case SimMode::Flow:     exes = { shipped("flow") };                       break;
    case SimMode::FlowComp: exes = { shipped("flow_comp") };                  break;
    case SimMode::Custom: {
        const QString p = currentSimulator();
        exes = { { QFileInfo(p).completeBaseName(), p } };
        break;
    }
    }
    QStringList missing, lines;
    QDateTime oldest;
    for (const auto& [name, path] : std::as_const(exes)) {
        const QFileInfo fi(path);
        if (path.isEmpty() || !fi.exists()) { missing << name; continue; }
        const QDateTime built = fi.lastModified();
        if (!oldest.isValid() || built < oldest) oldest = built;
        lines << QStringLiteral("%1: %2, %3")
                     .arg(name, QDir::toNativeSeparators(path), builtText(built));
    }
    if (!oldest.isValid()) {
        simAge_->setText(QStringLiteral("not found"));
        simAge_->setStyleSheet(QStringLiteral("color:%1;").arg(QLatin1String(kRed)));
        simAge_->setToolTip(simulatorMode() == SimMode::Custom
            ? QStringLiteral("no simulator at this path - pick one with Browse")
            : QStringLiteral("no %1 executable next to this program - reinstall "
                             "the package, or pick a build with Browse")
                  .arg(missing.join(QStringLiteral(" or "))));
        return;
    }
    const qint64 days = oldest.daysTo(QDateTime::currentDateTime());
    QString text = builtText(oldest);
    if (!missing.isEmpty())
        text += QStringLiteral(", no %1").arg(missing.join(QStringLiteral(" or ")));
    simAge_->setText(text);
    simAge_->setStyleSheet(QStringLiteral("color:%1;").arg(QLatin1String(
        days >= kStaleDays || !missing.isEmpty() ? kAmber : kGrey)));
    QString tip = lines.join(QLatin1Char('\n')) + QStringLiteral("\n\n");
    if (!missing.isEmpty())
        tip += QStringLiteral("No %1 was found next to this program, so the decks "
                              "that need it cannot run.\n\n")
                   .arg(missing.join(QStringLiteral(" or ")));
    tip += QStringLiteral(
        "when this build was last written - its own file date, so it holds for "
        "a build made anywhere (of two simulators, the older).\n\nIt turns amber "
        "past %1 days, which is not a verdict on the build, only a reminder to "
        "check it is the one you meant before reading much into what it "
        "produces.").arg(kStaleDays);
    simAge_->setToolTip(tip);
}

QString FlowGuiWindow::findSimulatorExe(const QString& name)
{
#ifdef Q_OS_WIN
    const QString exeName = name + QStringLiteral(".exe");
#else
    const QString exeName = name;
#endif
    const char* candidates[] = {
        ".", "build-mpi/opm-simulators/bin", "build/opm-simulators/bin"
    };
    QDir base(QCoreApplication::applicationDirPath());
    for (int up = 0; up < 4; ++up) {
        for (const char* c : candidates) {
            const QString p = base.filePath(QString::fromLatin1(c) + '/' + exeName);
            if (QFileInfo::exists(p)) return QDir::cleanPath(p);
        }
        if (!base.cdUp()) break;
    }
    return QString();
}

// The box changed: its date, the queue's Simulator column, and the log.
void FlowGuiWindow::simulatorChanged()
{
    updateSimulatorAge();
    for (int i = 0; i < jobs_.size(); ++i) refreshSimColumn(i);
    logSimulators();
}

// What the box's choice runs, one line per simulator and dated: the log is
// the record of which build produced a result.
void FlowGuiWindow::logSimulators()
{
    const SimMode mode = simulatorMode();
    if (mode == SimMode::Custom) {
        const QString p = currentSimulator();
        appendLog(QFileInfo::exists(p)
            ? QStringLiteral("simulator: %1  (override)   %2\n")
                  .arg(QDir::toNativeSeparators(p), builtText(QFileInfo(p).lastModified()))
            : QStringLiteral("WARNING: the simulator %1 does not exist\n")
                  .arg(QDir::toNativeSeparators(p)));
        return;
    }
    QStringList names;
    if (mode != SimMode::FlowComp) names << QStringLiteral("flow");
    if (mode != SimMode::Flow)     names << QStringLiteral("flow_comp");
    for (const QString& n : std::as_const(names)) {
        const QString p = findSimulatorExe(n);
        if (!p.isEmpty()) {
            appendLog(QStringLiteral("simulator: %1   %2\n")
                          .arg(QDir::toNativeSeparators(p),
                               builtText(QFileInfo(p).lastModified())));
            continue;
        }
        const QString what = mode != SimMode::Auto ? QStringLiteral("simulations")
                           : n == QLatin1String("flow") ? QStringLiteral("black-oil decks")
                                                        : QStringLiteral("compositional decks");
        appendLog(QStringLiteral("WARNING: no %1 executable found next to this "
                                 "program - %2 cannot be run.\n").arg(n, what));
    }
}

FlowGuiWindow::SimChoice FlowGuiWindow::simulatorFor(const Job& j) const
{
    const flowgui::DeckKind& k = j.kind;
    const bool comp = k.compositional();
    SimChoice c;
    // The deck in words, for the queue's tooltip and the log.
    if (k.kind == flowgui::DeckKind::Unknown)
        c.why = QStringLiteral("deck not read: %1").arg(k.error);
    else if (comp)
        c.why = QStringLiteral("compositional deck (COMPS %1 in RUNSPEC)").arg(k.comps);
    else if (!k.storage.isEmpty())
        c.why = QStringLiteral("%1 deck: its COMPS describe the storage model, "
                               "which flow runs").arg(k.storage);
    else if (k.alsoCompositional)
        c.why = QStringLiteral("black-oil deck as flow reads it; flow_comp reads the "
                               "compositional setup (COMPS %1) in its SKIP100 blocks "
                               "instead, so it can run the deck too").arg(k.compComps);
    else
        c.why = QStringLiteral("black-oil deck (no COMPS in RUNSPEC)");

    switch (simulatorMode()) {
    case SimMode::Auto:
        c.name = comp ? QStringLiteral("flow_comp") : QStringLiteral("flow");
        break;
    case SimMode::Flow:
        c.name = QStringLiteral("flow");
        c.mismatch = comp;
        break;
    case SimMode::FlowComp:
        c.name = QStringLiteral("flow_comp");
        c.mismatch = k.kind != flowgui::DeckKind::Unknown && !comp && !k.alsoCompositional;
        break;
    case SimMode::Custom: {
        c.exe  = currentSimulator();
        c.name = QFileInfo(c.exe).completeBaseName();
        const bool compExe = isCompositionalExe(c.name);
        c.mismatch = k.kind != flowgui::DeckKind::Unknown
                  && (comp ? !compExe : compExe && !k.alsoCompositional);
        c.found = QFileInfo::exists(c.exe);
        return c;
    }
    }
    c.exe   = findSimulatorExe(c.name);
    c.found = !c.exe.isEmpty();
    return c;
}

void FlowGuiWindow::detectKind(Job& j, bool force)
{
    const QDateTime stamp = QFileInfo(j.deck).lastModified();
    if (!force && j.kind.kind != flowgui::DeckKind::Unknown && stamp == j.kindStamp)
        return;
    j.kind = flowgui::detectDeckKind(j.deck);
    j.kindStamp = stamp;
}

// A deck may have been edited since it was read - in the Deck Editor or
// anywhere else - and a shipped simulator may have come or gone. Only queued
// jobs: one that ran keeps the simulator it ran with.
void FlowGuiWindow::refreshKinds()
{
    for (int i = 0; i < jobs_.size(); ++i) {
        if (jobs_[i].state != Job::Queued) continue;
        detectKind(jobs_[i], false);
        refreshSimColumn(i);
    }
}

void FlowGuiWindow::refreshSimColumn(int row)
{
    if (!jobTable_ || row < 0 || row >= jobs_.size()) return;
    QTableWidgetItem* item = jobTable_->item(row, ColSim);
    if (!item) return;
    const Job& j = jobs_[row];
    QString text, tip;
    const char* color = nullptr;
    if (j.state != Job::Queued && !j.ranExe.isEmpty()) {
        // What the run used, whatever the box says now.
        text = QFileInfo(j.ranExe).completeBaseName();
        tip  = QStringLiteral("%1 with %2")
                   .arg(j.state == Job::Running ? QStringLiteral("running")
                                                : QStringLiteral("ran"),
                        QDir::toNativeSeparators(j.ranExe));
    } else {
        const SimChoice c = simulatorFor(j);
        text = c.name;
        if (c.mismatch)
            text += j.kind.compositional() ? QStringLiteral("  (compositional deck)")
                                           : QStringLiteral("  (black-oil deck)");
        else if (j.kind.compositional())
            text += QStringLiteral("  (%1 comps)").arg(j.kind.comps);
        if (!c.found) {
            text += QStringLiteral("  - not found");
            color = kRed;
        } else if (c.mismatch) {
            color = kAmber;
        }
        tip = c.why;
        if (c.mismatch)
            tip += QStringLiteral("\n\nThe Simulator box runs every deck with %1; "
                                  "choose auto to run this one with %2.")
                       .arg(c.name, j.kind.compositional() ? QStringLiteral("flow_comp")
                                                           : QStringLiteral("flow"));
        tip += QStringLiteral("\n\n") + (c.found
            ? QDir::toNativeSeparators(c.exe)
            : QStringLiteral("no %1 executable found next to this program").arg(c.name));
        if (!j.kind.warning.isEmpty())
            tip += QStringLiteral("\n\nnote: ") + j.kind.warning;
    }
    item->setText(text);
    item->setToolTip(tip);
    if (color) item->setForeground(QColor(QLatin1String(color)));
    else       item->setData(Qt::ForegroundRole, QVariant());
}

FlowGuiWindow::FlowGuiWindow()
{
    updateWindowTitle();
    resize(1000, 720);
    setAcceptDrops(true);

    // --- Project menu: save/restore the whole session setup ----------------
    {
        QMenu* m = menuBar()->addMenu(QStringLiteral("&Project"));
        auto* aNew  = m->addAction(QStringLiteral("&New"));
        auto* aOpen = m->addAction(QStringLiteral("&Open..."));
        aOpen->setShortcut(QKeySequence::Open);
        m->addSeparator();
        auto* aSave = m->addAction(QStringLiteral("&Save"));
        aSave->setShortcut(QKeySequence::Save);
        auto* aSaveAs = m->addAction(QStringLiteral("Save &As..."));
        connect(aNew,    &QAction::triggered, this, [this] { newProject(); });
        connect(aOpen,   &QAction::triggered, this, [this] { openProject(); });
        connect(aSave,   &QAction::triggered, this, [this] { saveProject(); });
        connect(aSaveAs, &QAction::triggered, this, [this] { saveProjectAs(); });
    }

    tabs_ = new QTabWidget(this);

    // ================= Run tab ==============================================
    auto* runPage = new QWidget;
    auto* top = new QVBoxLayout(runPage);

    // --- simulator: flow or flow_comp by deck, one of them, or a build -----
    {
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel(QStringLiteral("Simulator:")));
        // A list, not a plain field: comparing a release build against one's
        // own is switching back and forth between two paths, and typing the
        // second one again each time is the annoying part.
        simBox_ = new QComboBox;
        simBox_->setEditable(true);
        simBox_->setInsertPolicy(QComboBox::NoInsert);   // the history is ours
        simBox_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        simBox_->lineEdit()->setPlaceholderText(
            QStringLiteral("auto - flow, or flow_comp for a compositional deck"));
        simBox_->setToolTip(QStringLiteral(
            "which simulator runs the queue:\n\n"
            "auto - each deck by its RUNSPEC: flow_comp for a compositional deck "
            "(COMPS, and neither CO2STORE nor H2STORE), flow for the rest. The "
            "queue's Simulator column shows what each deck gets.\n"
            "the shipped flow / flow_comp - that one for every deck.\n\n"
            "Below those, builds you have used before; Browse or type a path to "
            "run a build of your own."));
        setSimulators(QStringList(), QString(), SimMode::Auto);
        row->addWidget(simBox_, 1);
        auto* bsim = new QPushButton(QStringLiteral("Browse..."));
        row->addWidget(bsim);
        // Beside the picker, not only in the log: the log scrolls away behind
        // a run's output, and this is wanted at the moment of choosing.
        simAge_ = new QLabel;
        row->addWidget(simAge_);
        top->addLayout(row);
        connect(bsim, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
            const QString filter = QStringLiteral("Programs (*.exe);;All files (*)");
#else
            const QString filter = QStringLiteral("All files (*)");
#endif
            const QString f = QFileDialog::getOpenFileName(
                this, QStringLiteral("Select a simulator executable"),
                flowgui::startDir(QStringLiteral("simulator"), currentSimulator()),
                filter);
            if (f.isEmpty()) return;
            flowgui::rememberDir(QStringLiteral("simulator"), f);
            rememberSimulator(f);                    // to the top of the list
            simulatorChanged();
        });
        // Typing a path or picking one from the list: both report what will
        // run, and a typed one joins the list.
        connect(simBox_->lineEdit(), &QLineEdit::editingFinished, this, [this] {
            rememberSimulator(currentSimulator());
            simulatorChanged();
        });
        connect(simBox_, &QComboBox::activated, this, [this](int) { simulatorChanged(); });
    }

    // --- job table -----------------------------------------------------------
    {
        auto* box = new QGroupBox(QStringLiteral("Job queue  (drop *.DATA files anywhere)"));
        auto* row = new QHBoxLayout(box);
        jobTable_ = new QTableWidget(0, ColCount);
        jobTable_->setHorizontalHeaderLabels(
            { QStringLiteral("Deck"), QStringLiteral("Simulator"),
              QStringLiteral("Status"), QStringLiteral("Progress"),
              QStringLiteral("Elapsed"), QStringLiteral("ETA") });
        jobTable_->horizontalHeaderItem(ColSim)->setToolTip(QStringLiteral(
            "the simulator each deck runs with: flow_comp for a compositional "
            "deck and flow for the rest, unless the Simulator box above picks "
            "one for every deck. Amber: the deck is written for the other one."));
        jobTable_->horizontalHeader()->setSectionResizeMode(ColDeck, QHeaderView::Stretch);
        jobTable_->horizontalHeader()->setSectionResizeMode(ColSim,
                                                            QHeaderView::ResizeToContents);
        jobTable_->horizontalHeader()->setSectionResizeMode(ColProgress, QHeaderView::Fixed);
        jobTable_->setColumnWidth(ColProgress, 140);
        jobTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
        jobTable_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        jobTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        jobTable_->verticalHeader()->setVisible(false);
        row->addWidget(jobTable_, 1);

        auto* col = new QVBoxLayout;
        auto* badd  = new QPushButton(QStringLiteral("Add deck..."));
        auto* brem  = new QPushButton(QStringLiteral("Remove"));
        auto* bclr  = new QPushButton(QStringLiteral("Clear"));
        auto* bopen = new QPushButton(QStringLiteral("Open result folder"));
        auto* bedit = new QPushButton(QStringLiteral("View/Edit deck"));
        auto* bstru = new QPushButton(QStringLiteral("Well hierarchy"));
        bstru->setToolTip(QStringLiteral(
            "read the selected deck in the Well Hierarchy tab: FIELD down "
            "through the groups to the wells, the network, and how each well "
            "is put together"));
        auto* bprt  = new QPushButton(QStringLiteral("View PRT"));
        auto* bdbg  = new QPushButton(QStringLiteral("View DBG"));
        bprt->setToolTip(QStringLiteral("the run's print file (results, warnings, errors)"));
        bdbg->setToolTip(QStringLiteral("the run's debug file (developer diagnostics)"));
        bopen->setToolTip(QStringLiteral("open the run's output directory in the file manager"));
        connect(badd, &QPushButton::clicked, this, [this] { onAddDecks(); });
        connect(brem, &QPushButton::clicked, this, [this] {
            // Bottom up, so the rows still to be taken keep the indices they
            // have; jobs_ and the table are removed from in step.
            QList<int> rows;
            for (auto* it : jobTable_->selectedItems())
                if (!rows.contains(it->row())) rows << it->row();
            if (rows.isEmpty() && jobTable_->currentRow() >= 0)
                rows << jobTable_->currentRow();
            std::sort(rows.begin(), rows.end(), std::greater<int>());

            // The running job is not removable, but that is no reason to drop
            // the rest of the selection on the floor: take everything else and
            // say what was left behind.
            bool skippedRunning = false;
            int removed = 0;
            for (int r : std::as_const(rows)) {
                if (r < 0 || r >= jobs_.size()) continue;
                if (r == current_) { skippedRunning = true; continue; }
                jobs_.remove(r);
                if (current_ > r) --current_;
                jobTable_->removeRow(r);
                ++removed;
            }
            if (skippedRunning)
                QMessageBox::information(this, QLatin1String(kAppName),
                    removed > 0
                        ? QStringLiteral("Removed %1 deck(s). The running job was "
                                         "left in the queue - stop it first.").arg(removed)
                        : QStringLiteral("Stop the job before removing it."));
        });
        connect(bclr, &QPushButton::clicked, this, [this] {
            if (proc_) { QMessageBox::information(this, QLatin1String(kAppName),
                QStringLiteral("Stop the running job first.")); return; }
            // Take back the cases these jobs put in the other tabs, or a new
            // study starts with the last one's runs still listed. Only jobs
            // that actually ran have an outdir, and a case opened by hand
            // never matches one - those stay.
            QStringList produced;
            for (const Job& j : std::as_const(jobs_)) {
                if (j.outdir.isEmpty()) continue;
                produced << j.outdir + '/'
                            + flowgui::outputBaseName(
                                  j.outdir, QFileInfo(j.deck).completeBaseName())
                            + QStringLiteral(".SMSPEC");
            }
            jobs_.clear(); current_ = -1;
            jobTable_->setRowCount(0);
#ifdef FLOWGUI_HAVE_SUMMARY
            if (summary_ && !produced.isEmpty())
                if (const int n = summary_->removeCasesByPath(produced); n > 0)
                    appendLog(QStringLiteral(
                        "cleared the queue; removed %1 case(s) it had produced\n").arg(n));
#endif
        });
        connect(bopen, &QPushButton::clicked, this, [this] { openJobFolder(jobTable_->currentRow()); });
        connect(bprt,  &QPushButton::clicked, this,
                [this] { viewJobFile(jobTable_->currentRow(), QStringLiteral("PRT")); });
        connect(bdbg,  &QPushButton::clicked, this,
                [this] { viewJobFile(jobTable_->currentRow(), QStringLiteral("DBG")); });
        connect(jobTable_, &QTableWidget::cellDoubleClicked, this,
                [this](int row, int) { openJobFolder(row); });

        // The Deck column shows the full path, but a table cell is not
        // selectable text, so there was no way to get it out - and the path is
        // the thing people want from this table: to paste into a terminal, a
        // script, or a bug report. Right-click, or Ctrl+C on the selection.
        jobTable_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(jobTable_, &QTableWidget::customContextMenuRequested, this,
                [this](const QPoint& pos) {
            const QList<int> rows = selectedJobRows();
            if (rows.isEmpty()) return;
            QMenu menu(this);
            QAction* aDeck = menu.addAction(rows.size() > 1
                ? QStringLiteral("Copy %1 deck paths").arg(rows.size())
                : QStringLiteral("Copy deck path"));
            QAction* aOut = menu.addAction(QStringLiteral("Copy output directory"));
            // A queued job has no output directory yet: it is resolved when the
            // job starts, so there is nothing honest to copy before then.
            bool anyOut = false;
            for (int r : rows) if (!jobs_[r].outdir.isEmpty()) { anyOut = true; break; }
            aOut->setEnabled(anyOut);
            menu.addSeparator();
            QAction* aOpen = menu.addAction(QStringLiteral("Open result folder"));
            aOpen->setEnabled(rows.size() == 1);

            QAction* chosen = menu.exec(jobTable_->viewport()->mapToGlobal(pos));
            if (chosen == aDeck)      copySelectedJobPaths(false);
            else if (chosen == aOut)  copySelectedJobPaths(true);
            else if (chosen == aOpen) openJobFolder(rows.front());
        });
        auto* copySc = new QShortcut(QKeySequence::Copy, jobTable_);
        copySc->setContext(Qt::WidgetShortcut);
        connect(copySc, &QShortcut::activated, this,
                [this] { copySelectedJobPaths(false); });
        connect(bedit, &QPushButton::clicked, this, [this] {
            const int r = jobTable_->currentRow();
            if (r < 0 || r >= jobs_.size() || !deckEd_) return;
            deckEd_->openDeck(jobs_[r].deck);
            tabs_->setCurrentWidget(deckEd_);
        });
        // The same jump for the Well Hierarchy tab. A deck reaches the queue by
        // being browsed to, dropped on the window or restored with a project,
        // and having to find it a second time through the tab's own file
        // dialog is the sort of errand a queue exists to save.
#ifdef FLOWGUI_HAVE_DECKMODEL
        connect(bstru, &QPushButton::clicked, this, [this] {
            const int r = jobTable_->currentRow();
            if (r < 0 || r >= jobs_.size() || !structure_) return;
            // Idempotent: pressing it again on the deck already shown just
            // goes there. Re-reading is what the tab's own Open button is
            // for - it costs half a second on Norne and would throw away
            // the date being looked at.
            if (!flowgui::sameCasePath(structure_->shownDeck(), jobs_[r].deck))
                structure_->openDeck(jobs_[r].deck);
            tabs_->setCurrentWidget(structure_);
        });
#else
        // A build whose opm-common link check failed has no Well Hierarchy
        // tab (see CMakeLists.txt); the button stays, greyed, so the layout
        // is the same and the tooltip says why it does nothing.
        bstru->setEnabled(false);
        bstru->setToolTip(QStringLiteral(
            "not available in this build: flow-gui was built without the "
            "deck model (opm-common's Parser/Schedule did not link)"));
#endif
        // queue management on top; the result viewers (used after a run
        // finishes) grouped below
        for (auto* b : { badd, bedit, bstru, brem, bclr }) col->addWidget(b);
        col->addSpacing(16);
        for (auto* b : { bprt, bdbg, bopen }) col->addWidget(b);
        col->addStretch(1);
        row->addLayout(col);
        top->addWidget(box, 2);
    }

    // --- options -------------------------------------------------------------
    {
        auto* box  = new QGroupBox(QStringLiteral("Run options"));
        auto* grid = new QGridLayout(box);

        grid->addWidget(new QLabel(QStringLiteral("MPI ranks:")), 0, 0);
        ranksSpin_ = new QSpinBox;  ranksSpin_->setRange(1, 256);
        grid->addWidget(ranksSpin_, 0, 1);

        grid->addWidget(new QLabel(QStringLiteral("OMP threads:")), 0, 2);
        threadsSpin_ = new QSpinBox; threadsSpin_->setRange(1, 64);
        grid->addWidget(threadsSpin_, 0, 3);

        grid->addWidget(new QLabel(QStringLiteral("Output:")), 0, 4);
        outdirMode_ = new QComboBox;
        outdirMode_->addItem(QStringLiteral("next to deck (<deck>_run)"));
        outdirMode_->addItem(QStringLiteral("custom directory"));
        grid->addWidget(outdirMode_, 0, 5);
        grid->setColumnStretch(5, 1);

        grid->addWidget(new QLabel(QStringLiteral("Out dir:")), 1, 0);
        outdirEdit_ = new QLineEdit; outdirEdit_->setEnabled(false);
        grid->addWidget(outdirEdit_, 1, 1, 1, 4);
        auto* bout = new QPushButton(QStringLiteral("Browse..."));
        grid->addWidget(bout, 1, 5);
        connect(outdirMode_, &QComboBox::currentIndexChanged, this,
                [this](int i) { outdirEdit_->setEnabled(i == 1); });
        // The first entry names the folder a run will actually write to, which
        // the rank count is now part of.
        const auto showDefaultDir = [this](int ranks) {
            outdirMode_->setItemText(0, ranks > 1
                ? QStringLiteral("next to deck (<deck>_run_np%1)").arg(ranks)
                : QStringLiteral("next to deck (<deck>_run)"));
        };
        connect(ranksSpin_, &QSpinBox::valueChanged, this, showDefaultDir);
        showDefaultDir(ranksSpin_->value());
        connect(bout, &QPushButton::clicked, this, [this] { onBrowseOutdir(); });

        grid->addWidget(new QLabel(QStringLiteral("Extra options:")), 2, 0);
        extraEdit_ = new QLineEdit;
        extraEdit_->setToolTip(QStringLiteral(
            "additional simulator command line options, e.g. --linear-solver=ilu0"));
        grid->addWidget(extraEdit_, 2, 1, 1, 4);
        tuningChk_ = new QCheckBox(QStringLiteral("TUNING"));
        tuningChk_->setToolTip(QStringLiteral(
            "--enable-tuning : honor the deck's TUNING keyword (time-step "
            "control etc. set in the schedule); off by default (flow's own "
            "default) - the deck's initial time-stepping is used throughout"));
        grid->addWidget(tuningChk_, 2, 5);
        top->addWidget(box);
    }

    // --- run / stop / clear-log ---------------------------------------------
    {
        auto* row = new QHBoxLayout;
        runBtn_    = new QPushButton(QStringLiteral("Run queue"));
        runSelBtn_ = new QPushButton(QStringLiteral("Run selected"));
        stopBtn_ = new QPushButton(QStringLiteral("Stop queue"));
        auto* skipBtn = new QPushButton(QStringLiteral("Skip job"));
        auto* valBtn  = new QPushButton(QStringLiteral("Validate deck"));
        auto* bclear  = new QPushButton(QStringLiteral("Clear log"));
        stopBtn_->setEnabled(false);
        skipBtn->setEnabled(false);
        runSelBtn_->setToolTip(QStringLiteral(
            "run only the decks selected in the queue above (Ctrl/Shift-click "
            "for several), leaving the rest untouched"));
        stopBtn_->setToolTip(QStringLiteral("kill the running job and abort the remaining queue"));
        skipBtn->setToolTip(QStringLiteral("kill the running job and continue with the next one"));
        valBtn->setToolTip(QStringLiteral("parse-and-initialize the selected deck without running "
                                          "the simulation (--enable-dry-run, with the "
                                          "simulator the deck runs with)"));
        connect(runBtn_,    &QPushButton::clicked, this, [this] { onRun(false); });
        connect(runSelBtn_, &QPushButton::clicked, this, [this] { onRun(true); });
        connect(stopBtn_, &QPushButton::clicked, this, [this] { stopCurrentJob(); });
        connect(skipBtn,  &QPushButton::clicked, this, [this] { skipCurrentJob(); });
        connect(valBtn,   &QPushButton::clicked, this, [this] { validateSelectedDeck(); });
        connect(bclear,   &QPushButton::clicked, this, [this] { logView_->clear(); });
        skipBtn_ = skipBtn;   // enabled/disabled together with Stop in setRunning()
        row->addWidget(runSelBtn_); row->addWidget(runBtn_);
        row->addWidget(stopBtn_); row->addWidget(skipBtn);
        row->addWidget(valBtn);  row->addWidget(bclear);
        row->addStretch(1);
        top->addLayout(row);
    }

    // --- log -----------------------------------------------------------------
    logView_ = new QPlainTextEdit;
    logView_->setReadOnly(true);
    logView_->setMaximumBlockCount(200000);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(9);
    logView_->setFont(mono);
    top->addWidget(logView_, 3);

    tabs_->addTab(runPage, QStringLiteral("Run"));

    // ================= Summary plots tab ====================================
#ifdef FLOWGUI_HAVE_SUMMARY
    summary_ = new SummaryPlotWidget;
    tabs_->addTab(summary_, QStringLiteral("Summary Plots"));
#endif

    // ================= 3D view tab ==========================================
#ifdef FLOWGUI_HAVE_3D
    viewer3D_ = new Viewer3DWidget;
    tabs_->addTab(viewer3D_, QStringLiteral("3D View"));
#ifdef FLOWGUI_HAVE_SUMMARY
    if (summary_) {
        connect(summary_, &SummaryPlotWidget::caseAdded, viewer3D_,
                [this](const QString& label, const QString& path) {
                    viewer3D_->addCase(label, path);
                });
        connect(summary_, &SummaryPlotWidget::caseRenamed, viewer3D_,
                [this](const QString& path, const QString& label) {
                    viewer3D_->renameCase(path, label);
                });
        connect(summary_, &SummaryPlotWidget::caseRemoved, viewer3D_,
                [this](const QString& path) { viewer3D_->removeCase(path); });
        connect(summary_, &SummaryPlotWidget::caseOrder, viewer3D_,
                [this](const QStringList& paths) { viewer3D_->reorderCases(paths); });
    }
#endif
    // "Open EGRID..." hands its file here rather than adding it itself. The
    // Summary tab owns the case list: it is what recognises a case arriving
    // spelled two ways, and what tags two runs sharing a file name with the
    // folder that separates them. The case comes back to the 3D tab through
    // caseAdded, named once and named the same everywhere.
    connect(viewer3D_, &Viewer3DWidget::openCaseRequested, this,
            [this](const QString& smspec) { openCaseEverywhere(smspec); });
#endif

    // ================= Compare tab ==========================================
    // A tab of its own, beside running and plotting rather than tucked behind
    // a button on one of them: "do these two runs agree" is a task people come
    // here to do, and it needs the case list the Summary tab keeps, mirrored
    // the same way the 3D tab mirrors it.
#if defined(FLOWGUI_HAVE_SUMMARY)
    compare_ = new flowgui::RestartComparePanel;
    tabs_->addTab(compare_, QStringLiteral("Compare"));
    if (summary_) {
        connect(summary_, &SummaryPlotWidget::caseAdded, compare_,
                [this](const QString& label, const QString& path) {
                    compare_->addCase(label, path);
                });
        connect(summary_, &SummaryPlotWidget::caseRenamed, compare_,
                [this](const QString& path, const QString& label) {
                    compare_->renameCase(path, label);
                });
        connect(summary_, &SummaryPlotWidget::caseRemoved, compare_,
                [this](const QString& path) { compare_->removeCase(path); });
        connect(summary_, &SummaryPlotWidget::caseOrder, compare_,
                [this](const QStringList& paths) { compare_->reorderCases(paths); });
    }
    connect(compare_, &flowgui::RestartComparePanel::openCaseRequested, this,
            [this](const QString& smspec) { openCaseEverywhere(smspec); });
#endif

    // ================= Well Hierarchy tab ===================================
    // What the field looks like: which groups feed which, where the wells
    // hang, and how the network is plumbed. Read from the deck, so it answers
    // before a run rather than after one.
#ifdef FLOWGUI_HAVE_DECKMODEL
    structure_ = new flowgui::StructurePanel;
    tabs_->addTab(structure_, QStringLiteral("Well Hierarchy"));
#endif

    // ================= Deck editor tab ======================================
    deckEd_ = new DeckEditorWidget;
    tabs_->addTab(deckEd_, QStringLiteral("Deck Editor"));

    setCentralWidget(tabs_);

    // Tick the running job's Elapsed/ETA once a second so they advance even
    // while flow is quiet between report steps.
    auto* tick = new QTimer(this);
    tick->setInterval(1000);
    connect(tick, &QTimer::timeout, this, [this] {
        if (current_ >= 0 && current_ < jobs_.size() &&
            jobs_[current_].state == Job::Running)
            refreshRow(current_);
    });
    tick->start();

    // A working directory that no longer exists (the GUI was started from a
    // run folder a later run cleaned out) makes opm-common refuse every
    // summary and grid file with "cannot get current path", which reads like
    // the cases are broken rather than the directory. Step out of it once,
    // here, and say so - the tabs re-check before each read.
    const QString moved = flowgui::ensureWorkingDirectory();

    loadSettings();
    updateSimulatorAge();
    // The date is the file's, and a rebuild while the GUI is open changes it;
    // "2 minutes ago" also goes stale by itself.
    auto* ageTick = new QTimer(this);
    ageTick->setInterval(30000);
    // A queued deck edited in the meantime may now want the other simulator.
    connect(ageTick, &QTimer::timeout, this, [this] {
        updateSimulatorAge();
        refreshKinds();
    });
    ageTick->start();

    // The GUI's own age, by the same file date as the simulator's. A version
    // number does not move between two builds of the same source, so on its
    // own it cannot tell this morning's build from one left over for months.
    const QDateTime guiBuilt =
        QFileInfo(QCoreApplication::applicationFilePath()).lastModified();
    appendLog(QString::fromLatin1("%1 %2, built %3 (%4)"
                                  " - queue OPM Flow simulations and watch them run.\n")
                  .arg(QLatin1String(kAppName), QLatin1String(kVersion),
                       guiBuilt.toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                       flowgui::ageText(guiBuilt)));
    if (!moved.isEmpty())
        appendLog(QStringLiteral("NOTE: the directory this was started from is gone; "
                                 "working from %1 instead\n")
                      .arg(QDir::toNativeSeparators(moved)));
    logSimulators();

    // Say so when a pip-installed Intel MPI is being picked up. It is the one
    // piece of setup this build asks of the user, and the failure mode without
    // it is a missing-DLL box that names impi.dll and nothing else - so the
    // log should show plainly whether it was found.
    const QString impi = flowgui::intelMpiRuntimeDir();
    if (!impi.isEmpty())
        appendLog(QStringLiteral("Intel MPI runtime: %1\n").arg(impi));
}

// ---------------------------------------------------------------------------
// A case picked in any tab, registered once. The Summary tab owns the list -
// it dedupes, it tags two runs that share a name, and it is what the project
// file records - so everything else routes through it and receives the case
// back already named. Without summary support the tabs keep their own copy,
// which is the most that can be offered then.
void FlowGuiWindow::openCaseEverywhere(const QString& smspecPath)
{
    if (smspecPath.isEmpty()) return;
#ifdef FLOWGUI_HAVE_SUMMARY
    if (summary_) {
        const QString label = QFileInfo(smspecPath).completeBaseName();
        summary_->addCase(label, smspecPath);   // tags, dedupes, then emits
        return;
    }
#endif
#ifdef FLOWGUI_HAVE_3D
    if (viewer3D_)
        viewer3D_->addCase(QFileInfo(smspecPath).completeBaseName(), smspecPath);
#endif
}

void FlowGuiWindow::loadSettings()
{
    QSettings s(QStringLiteral("OPM"), QLatin1String(kAppName));
    const QString sim = s.value(QStringLiteral("simulator")).toString();
    setSimulators(s.value(QStringLiteral("simulators")).toStringList(), sim,
                  simModeFromKey(s.value(QStringLiteral("simulatorMode")).toString(), sim));
    ranksSpin_->setValue(s.value(QStringLiteral("ranks"), 1).toInt());
    threadsSpin_->setValue(s.value(QStringLiteral("threads"), 1).toInt());
    outdirMode_->setCurrentIndex(s.value(QStringLiteral("outmode"), 0).toInt());
    outdirEdit_->setText(s.value(QStringLiteral("outdir")).toString());
    outdirEdit_->setEnabled(outdirMode_->currentIndex() == 1);
    extraEdit_->setText(s.value(QStringLiteral("extra")).toString());
    tuningChk_->setChecked(s.value(QStringLiteral("tuning"), false).toBool());
    restoreGeometry(s.value(QStringLiteral("geometry")).toByteArray());

    // Restore the job queue from the previous session (decks that still
    // exist), with what each job did if that was recorded.
    const QJsonArray jobs = jsonArrayFromSetting(s.value(QStringLiteral("jobs")));
    if (!jobs.isEmpty()) {
        restoreJobs(jobs);
    } else {
        QStringList restored;
        for (const QString& d : s.value(QStringLiteral("queue")).toStringList())
            if (QFileInfo::exists(d)) restored << d;
        if (!restored.isEmpty()) addDecks(restored);
    }

    // ... and the working setup itself: the plotted cases and what each
    // subplot shows, the 3D view's case and property, the decks open in the
    // editor, and which tab was in front. Picking up where the last session
    // left off is the point of all of it.
    restoreUiState(jsonFromSetting(s.value(QStringLiteral("ui"))));

    // The project the session belonged to, so Save keeps writing to it and
    // the title bar still names it.
    const QString proj = s.value(QStringLiteral("projectPath")).toString();
    if (!proj.isEmpty() && QFileInfo::exists(proj)) projectPath_ = proj;
    updateWindowTitle();
}

void FlowGuiWindow::saveSettings()
{
    QSettings s(QStringLiteral("OPM"), QLatin1String(kAppName));
    s.setValue(QStringLiteral("simulatorMode"), simModeKey(simulatorMode()));
    s.setValue(QStringLiteral("simulator"),  currentSimulator());
    s.setValue(QStringLiteral("simulators"), simulators());
    s.setValue(QStringLiteral("ranks"),   ranksSpin_->value());
    s.setValue(QStringLiteral("threads"), threadsSpin_->value());
    s.setValue(QStringLiteral("outmode"), outdirMode_->currentIndex());
    s.setValue(QStringLiteral("outdir"),  outdirEdit_->text());
    s.setValue(QStringLiteral("extra"),   extraEdit_->text());
    s.setValue(QStringLiteral("tuning"),  tuningChk_->isChecked());
    s.setValue(QStringLiteral("geometry"), saveGeometry());
    s.setValue(QStringLiteral("projectPath"), projectPath_);

    QStringList queue;                       // kept for older versions
    for (const Job& j : jobs_) queue << j.deck;
    s.setValue(QStringLiteral("queue"), queue);
    s.setValue(QStringLiteral("jobs"), settingFromJson(jobsState()));
    s.setValue(QStringLiteral("ui"),   settingFromJson(collectUiState()));
}

void FlowGuiWindow::changeEvent(QEvent* ev)
{
    if (ev->type() == QEvent::ActivationChange && isActiveWindow()) {
        updateSimulatorAge();
        refreshKinds();
    }
    QMainWindow::changeEvent(ev);
}

void FlowGuiWindow::closeEvent(QCloseEvent* ev)
{
    if (deckEd_ && deckEd_->hasUnsavedChanges()) {
        const auto a = QMessageBox::question(
            this, QLatin1String(kAppName),
            QStringLiteral("The deck editor has unsaved changes. Quit anyway?"));
        if (a != QMessageBox::Yes) { ev->ignore(); return; }
    }
    if (proc_ && proc_->state() != QProcess::NotRunning) {
        const auto answer = QMessageBox::question(
            this, QLatin1String(kAppName),
            QStringLiteral("A simulation is still running. Stop it and quit?"));
        if (answer != QMessageBox::Yes) { ev->ignore(); return; }
        stopCurrentJob();
        proc_->waitForFinished(3000);
    }
    saveSettings();
    ev->accept();
}

// ---------------------------------------------------------------------------
void FlowGuiWindow::dragEnterEvent(QDragEnterEvent* ev)
{
    if (ev->mimeData()->hasUrls()) {
        for (const QUrl& u : ev->mimeData()->urls()) {
            const QString f = u.toLocalFile();
            if (f.endsWith(QStringLiteral(".data"),   Qt::CaseInsensitive) ||
                f.endsWith(QStringLiteral(".smspec"), Qt::CaseInsensitive)) {
                ev->acceptProposedAction();
                return;
            }
        }
    }
}

void FlowGuiWindow::dropEvent(QDropEvent* ev)
{
    QStringList decks;
    QString smspec;
    for (const QUrl& u : ev->mimeData()->urls()) {
        const QString f = u.toLocalFile();
        if (f.endsWith(QStringLiteral(".data"), Qt::CaseInsensitive))
            decks << f;
        else if (f.endsWith(QStringLiteral(".smspec"), Qt::CaseInsensitive))
            smspec = f;
    }
    addDecks(decks);
#ifdef FLOWGUI_HAVE_SUMMARY
    // Dropping a finished run's SMSPEC opens it straight in the Results tab.
    if (!smspec.isEmpty() && summary_) {
        summary_->addCase(QFileInfo(smspec).completeBaseName(), smspec);
        summary_->activateCase(smspec);
        tabs_->setCurrentWidget(summary_);
    }
#endif
}

void FlowGuiWindow::onAddDecks()
{
    const QStringList files = QFileDialog::getOpenFileNames(
        this, QStringLiteral("Select input deck(s)"),
        flowgui::startDir(QStringLiteral("deck"),
                          jobs_.isEmpty() ? QString() : jobs_.last().deck),
        QStringLiteral("Eclipse decks (*.DATA *.data);;All files (*)"));
    if (files.isEmpty()) return;
    flowgui::rememberDir(QStringLiteral("deck"), files.first());
    addDecks(files);
}

void FlowGuiWindow::addDecks(const QStringList& files)
{
    // A deck already queued is not added twice. Two rows for one deck run the
    // same deck with the same options into the same output directory, so the
    // second would quietly overwrite the first one's results - and re-running
    // a finished job is what Run queue already offers. The existing row is
    // selected instead, so the answer to "where did it go" is on screen.
    int duplicates = 0;
    int firstExisting = -1;
    for (const QString& f : files) {
        int existing = -1;
        for (int i = 0; i < jobs_.size(); ++i)
            if (flowgui::sameCasePath(jobs_[i].deck, f)) { existing = i; break; }
        if (existing >= 0) {
            ++duplicates;
            if (firstExisting < 0) firstExisting = existing;
            appendLog(QStringLiteral("already in the queue, not added again: %1\n")
                          .arg(QDir::toNativeSeparators(f)));
            continue;
        }
        Job j; j.deck = QDir::toNativeSeparators(f);
        detectKind(j, true);
#ifdef FLOWGUI_HAVE_SUMMARY
        // If this deck already has finished output next to it, register the
        // case so its results are immediately available in the Results tab.
        if (summary_) {
            const QFileInfo di(f);
            // Where this deck would write now, then the plain name: output from
            // before the rank count was in it is still worth picking up.
            for (const QString& prevDir : { defaultRunDir(di, ranksSpin_->value()),
                                            defaultRunDir(di, 1) }) {
                const QString prev = prevDir + '/'
                    + flowgui::outputBaseName(prevDir, di.completeBaseName())
                    + QStringLiteral(".SMSPEC");
                if (QFileInfo::exists(prev)) {
                    summary_->addCase(di.completeBaseName(), prev);
                    break;
                }
            }
        }
#endif
        jobs_.push_back(j);
        const int r = jobTable_->rowCount();
        jobTable_->insertRow(r);
        jobTable_->setItem(r, ColDeck, new QTableWidgetItem(j.deck));
        jobTable_->setItem(r, ColSim,  new QTableWidgetItem);
        jobTable_->setItem(r, ColStatus,  new QTableWidgetItem(QStringLiteral("queued")));
        auto* bar = new QProgressBar;
        bar->setRange(0, 100); bar->setValue(0); bar->setTextVisible(true);
        jobTable_->setCellWidget(r, ColProgress, bar);
        jobTable_->setItem(r, ColElapsed, new QTableWidgetItem(QStringLiteral("-")));
        jobTable_->setItem(r, ColEta,     new QTableWidgetItem(QStringLiteral("-")));
        refreshSimColumn(r);
    }

    if (firstExisting >= 0) {
        jobTable_->clearSelection();
        jobTable_->selectRow(firstExisting);
        jobTable_->scrollToItem(jobTable_->item(firstExisting, ColDeck));
        jobTable_->setCurrentCell(firstExisting, ColDeck);
        appendLog(QStringLiteral("%1 deck(s) were already queued; showing the first\n")
                      .arg(duplicates));
    }
}

void FlowGuiWindow::onBrowseOutdir()
{
    QFileDialog dlg(this, QStringLiteral("Select or create the output directory"),
                    flowgui::startDir(QStringLiteral("outdir"), outdirEdit_->text()));
    dlg.setFileMode(QFileDialog::Directory);
    dlg.setOption(QFileDialog::ShowDirsOnly);
    dlg.setOption(QFileDialog::DontUseNativeDialog);

    // Renaming a freshly created folder can leave the "Directory:" box on the
    // old name: Qt only refreshes it when the box still holds exactly that
    // name, so anything else typed or selected in between makes it go stale.
    // Choosing then points at a folder that no longer exists - and the mkpath
    // below would helpfully create it. Track the renames instead: keep the box
    // on the folder just named, and never resurrect a name renamed away here.
    QHash<QString, QString> renamed;      // old absolute path -> new one
    auto* nameEdit = dlg.findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
    if (auto* model = dlg.findChild<QFileSystemModel*>()) {
        connect(model, &QFileSystemModel::fileRenamed, &dlg,
                [&renamed, nameEdit](const QString& path, const QString& oldName,
                                     const QString& newName) {
            renamed.insert(QDir::cleanPath(QDir(path).filePath(oldName)),
                           QDir::cleanPath(QDir(path).filePath(newName)));
            if (nameEdit) nameEdit->setText(newName);
        });
    }

    if (dlg.exec() == QDialog::Accepted && !dlg.selectedFiles().isEmpty()) {
        QString d = dlg.selectedFiles().first();
        if (const auto it = renamed.constFind(QDir::cleanPath(d));
            it != renamed.constEnd())
            d = it.value();               // the folder was renamed in this dialog
        if (!QDir().mkpath(d)) {
            QMessageBox::warning(this, QLatin1String(kAppName),
                QStringLiteral("Could not create directory:\n%1").arg(d));
            return;
        }
        outdirEdit_->setText(QDir::toNativeSeparators(d));
        outdirMode_->setCurrentIndex(1);
    }
}

// ---------------------------------------------------------------------------
void FlowGuiWindow::appendLog(const QString& text)
{
    // Batch appends and flush at most every 100 ms: very chatty simulations
    // would otherwise spend the UI thread's time on per-chunk text layout.
    logPend_ += text;
    if (!logTimer_) {
        logTimer_ = new QTimer(this);
        logTimer_->setSingleShot(true);
        logTimer_->setInterval(100);
        connect(logTimer_, &QTimer::timeout, this, [this] { flushLog(); });
    }
    if (!logTimer_->isActive()) logTimer_->start();
}

void FlowGuiWindow::flushLog()
{
    if (logPend_.isEmpty()) return;
    QString clean;
    clean.swap(logPend_);
    clean.remove(QLatin1Char('\r'));

    // Append without disturbing the user's scroll position: stick to the
    // bottom only if the view is already at (or near) the bottom.
    auto* sb = logView_->verticalScrollBar();
    const bool atBottom = sb->value() >= sb->maximum() - 4;
    QTextCursor c(logView_->document());
    c.movePosition(QTextCursor::End);
    c.insertText(clean);
    if (atBottom) sb->setValue(sb->maximum());
}

void FlowGuiWindow::setRunning(bool on)
{
    runBtn_->setEnabled(!on);
    runSelBtn_->setEnabled(!on);
    stopBtn_->setEnabled(on);
    if (skipBtn_) skipBtn_->setEnabled(on);
}

QString FlowGuiWindow::jobEta(const Job& j) const
{
    if (j.state != Job::Running || j.progressDays <= 0.0 || j.totalDays <= 0.0)
        return QStringLiteral("-");
    const double frac = j.progressDays / j.totalDays;
    if (frac <= 0.001) return QStringLiteral("-");
    const qint64 eta = static_cast<qint64>(jobTimer_.elapsed() * (1.0 - frac) / frac);
    return fmtDuration(eta);
}

void FlowGuiWindow::refreshRow(int i)
{
    if (i < 0 || i >= jobs_.size()) return;
    const Job& j = jobs_[i];
    static const char* names[] = { "queued", "running", "done", "FAILED", "stopped" };
    jobTable_->item(i, ColStatus)->setText(QLatin1String(names[j.state]));
    if (auto* bar = qobject_cast<QProgressBar*>(jobTable_->cellWidget(i, ColProgress))) {
        int pct = 0;
        if (j.state == Job::Done) pct = 100;
        else if (j.totalDays > 0) pct = int(100.0 * j.progressDays / j.totalDays);
        bar->setValue(qBound(0, pct, 100));
    }
    const qint64 el = (j.state == Job::Running) ? jobTimer_.elapsed() : j.elapsedMs;
    jobTable_->item(i, ColElapsed)->setText(el > 0 ? fmtDuration(el) : QStringLiteral("-"));
    jobTable_->item(i, ColEta)->setText(
        j.state == Job::Running ? jobEta(j)
        : j.state == Job::Failed ? QStringLiteral("exit %1").arg(j.exitCode)
        : QStringLiteral("-"));
    refreshSimColumn(i);
}

void FlowGuiWindow::parseProgress(const QString& chunk)
{
    if (current_ < 0) return;
    // flow prints e.g. "Report step 49/247 at day 561/3312, date = 21-May-1999"
    static const QRegularExpression re(QStringLiteral(
        R"(Report step\s+(\d+)/(\d+)\s+at day\s+([0-9.]+)/([0-9.]+))"));
    lineBuf_ += chunk;
    int nl;
    while ((nl = lineBuf_.indexOf(QLatin1Char('\n'))) >= 0) {
        const QString line = lineBuf_.left(nl);
        lineBuf_.remove(0, nl + 1);
        const auto m = re.match(line);
        if (m.hasMatch()) {
            Job& j = jobs_[current_];
            j.reportStep   = m.captured(1).toInt();
            j.reportTotal  = m.captured(2).toInt();
            j.progressDays = m.captured(3).toDouble();
            j.totalDays    = m.captured(4).toDouble();
        }
    }
    refreshRow(current_);
}

// ---------------------------------------------------------------------------
bool FlowGuiWindow::flushDeckEdits()
{
    // flow reads the decks from disk on every run, so unsaved editor changes
    // would silently run the OLD file: offer to write them out first.
    if (!deckEd_ || !deckEd_->hasUnsavedChanges()) return true;
    const auto a = QMessageBox::question(this, QLatin1String(kAppName),
        QStringLiteral("The deck editor has unsaved changes.\n"
                       "Save them before running? (flow reads the decks from "
                       "disk, so unsaved edits would not take effect.)"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);
    if (a == QMessageBox::Cancel) return false;
    if (a == QMessageBox::Save) {
        deckEd_->saveAllTabs();
        appendLog(QStringLiteral("deck editor changes saved before the run\n"));
    }
    return true;
}

void FlowGuiWindow::onRun(bool selectedOnly)
{
    if (proc_ && proc_->state() != QProcess::NotRunning) return;

    // Candidate rows: the selection, or the whole queue.
    QList<int> rows;
    if (selectedOnly) {
        QSet<int> uniq;
        const auto sel = jobTable_->selectionModel()->selectedIndexes();
        for (const auto& ix : sel) uniq.insert(ix.row());
        rows = QList<int>(uniq.begin(), uniq.end());
        std::sort(rows.begin(), rows.end());
        if (rows.isEmpty()) {
            QMessageBox::information(this, QLatin1String(kAppName),
                QStringLiteral("Select one or more decks in the queue first "
                               "(Ctrl/Shift-click for several)."));
            return;
        }
    } else {
        for (int i = 0; i < jobs_.size(); ++i) rows << i;
    }

    bool anyQueued = false, anyFinished = false;
    for (int r : std::as_const(rows)) {
        const Job& j = jobs_[r];
        anyQueued   |= (j.state == Job::Queued);
        anyFinished |= (j.state == Job::Done || j.state == Job::Failed
                        || j.state == Job::Stopped);
    }
    if (!anyQueued && !anyFinished) {
        QMessageBox::information(this, QLatin1String(kAppName),
            QStringLiteral("Add at least one input deck (*.DATA) to the queue first."));
        return;
    }
    if (!anyQueued) {   // everything selected already ran - confirmed re-run
        const auto a = QMessageBox::question(this, QLatin1String(kAppName),
            selectedOnly
                ? QStringLiteral("The selected job(s) have already run.\n"
                                 "Re-run them? Previous results in their output "
                                 "directories will be overwritten.")
                : QStringLiteral("All jobs in the queue have already run.\n"
                                 "Re-run them? Previous results in their output "
                                 "directories will be overwritten."),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (a != QMessageBox::Yes) return;
        for (int i : std::as_const(rows)) {
            Job& j = jobs_[i];
            if (j.state != Job::Done && j.state != Job::Failed
                && j.state != Job::Stopped) continue;
            j.state        = Job::Queued;
            j.progressDays = 0.0;
            j.totalDays    = 0.0;
            j.reportStep   = 0;
            j.reportTotal  = 0;
            j.elapsedMs    = 0;
            j.exitCode     = 0;
            refreshRow(i);
        }
        appendLog(selectedOnly ? QStringLiteral("re-running the selected job(s)\n")
                               : QStringLiteral("re-running the queue\n"));
    }
    if (!flushDeckEdits()) return;

    // Mark this batch: only these rows are picked up by the runner.
    for (Job& j : jobs_) j.inRun = false;
    int batch = 0;
    for (int r : std::as_const(rows))
        if (jobs_[r].state == Job::Queued) { jobs_[r].inRun = true; ++batch; }
    if (selectedOnly)
        appendLog(QStringLiteral("running %1 selected job(s) of %2 in the queue\n")
                      .arg(batch).arg(jobs_.size()));

    // Each deck's simulator, decided now: the Simulator box may have changed
    // since the decks were queued, and a deck may have been edited.
    updateSimulatorAge();
    QStringList missing, used, notes;
    for (int r : std::as_const(rows)) {
        Job& j = jobs_[r];
        if (!j.inRun) continue;
        detectKind(j, true);
        refreshSimColumn(r);
        const SimChoice c = simulatorFor(j);
        const QString deckName = QFileInfo(j.deck).fileName();
        if (!c.found) {
            missing << QStringLiteral("%1  (needs %2)").arg(deckName, c.name);
            continue;
        }
        if (!used.contains(c.exe)) used << c.exe;
        if (c.mismatch)
            notes << QStringLiteral("note: %1 is a %2 - the Simulator box runs it with %3\n")
                         .arg(deckName, c.why, c.name);
    }
    if (!missing.isEmpty()) {
        QMessageBox::critical(this, QLatin1String(kAppName),
            simulatorMode() == SimMode::Custom
                ? QStringLiteral("The simulator given in the Simulator field does "
                                 "not exist:\n%1").arg(currentSimulator())
                : QStringLiteral("These decks need a simulator that was not found "
                                 "next to this program:\n\n%1\n\nReinstall the "
                                 "package, or pick a build in the Simulator box.")
                      .arg(missing.join(QLatin1Char('\n'))));
        return;
    }
    // Which builds this batch runs, dated at the moment it starts.
    for (const QString& exe : std::as_const(used))
        appendLog(QStringLiteral("simulator: %1   %2\n")
                      .arg(QDir::toNativeSeparators(exe),
                           builtText(QFileInfo(exe).lastModified())));
    for (const QString& n : std::as_const(notes)) appendLog(n);
    const int cores = QThread::idealThreadCount();
    if (cores > 0 && ranksSpin_->value() * threadsSpin_->value() > cores)
        appendLog(QStringLiteral("note: %1 ranks x %2 threads oversubscribes the "
                                 "%3 logical cores of this machine.\n")
                      .arg(ranksSpin_->value()).arg(threadsSpin_->value()).arg(cores));
    aborted_ = false;
    // Mark where this batch begins rather than clearing what came before it.
    // A run that fails to start leaves no PRT, so the log is the only record
    // of why - and that is exactly the run someone fixes and starts again.
    // Dated, because a long log is read backwards from whatever went wrong.
    appendLog(QStringLiteral("\n================================================================\n"
                             "  run started %1  -  %2 job(s)\n"
                             "================================================================\n")
                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")))
                  .arg(batch));
    setRunning(true);
    saveSettings();
    startNextJob();
}

void FlowGuiWindow::startNextJob()
{
    current_ = -1;
    if (!aborted_)
        for (int i = 0; i < jobs_.size(); ++i)
            if (jobs_[i].state == Job::Queued && jobs_[i].inRun) { current_ = i; break; }

    if (current_ < 0) {                       // queue finished
        int ok = 0, fail = 0;
        for (const Job& j : jobs_) {
            if (!j.inRun) continue;           // count this batch only
            if (j.state == Job::Done)   ++ok;
            if (j.state == Job::Failed) ++fail;
        }
        appendLog(aborted_ ? QStringLiteral("\n*** queue aborted ***\n")
                           : QStringLiteral("\n*** queue complete: %1 ok, %2 failed ***\n")
                                 .arg(ok).arg(fail));
        if (!aborted_) notifyQueueDone(ok, fail);
        setRunning(false);
        return;
    }

    Job& j = jobs_[current_];
    const QFileInfo deckInfo(j.deck);
    // The deck is read again at its turn: in a long queue it can be edited
    // between the Run press and now.
    detectKind(j, true);
    const SimChoice sim = simulatorFor(j);
    if (!sim.found) {
        appendLog(QStringLiteral("FAILED: %1 needs %2, which was not found\n")
                      .arg(deckInfo.fileName(), sim.name));
        j.state = Job::Failed;
        refreshRow(current_);
        startNextJob();
        return;
    }
    const QString exe = sim.exe;
    if (outdirMode_->currentIndex() == 1 && !outdirEdit_->text().isEmpty())
        j.outdir = outdirEdit_->text();
    else
        j.outdir = defaultRunDir(deckInfo, ranksSpin_->value());
    if (!QDir().mkpath(j.outdir)) {
        appendLog(QStringLiteral("FAILED to create output directory %1\n").arg(j.outdir));
        j.state = Job::Failed;
        refreshRow(current_);
        startNextJob();
        return;
    }

    const int ranks   = ranksSpin_->value();
    const int threads = threadsSpin_->value();
    QString     program;
    QStringList args;
    if (ranks > 1) {
        // Not a bare "mpiexec": that resolves against PATH, where MS-MPI's
        // installer puts its own, and launching an Intel-MPI flow with it
        // aborts in MPI_Init before the deck is opened. The launcher has to
        // match the MPI the simulator links.
        program = QStringLiteral("mpiexec");
        if (flowgui::linksIntelMpi(exe)) {
            const QString impiexec = flowgui::intelMpiExec();
            if (impiexec.isEmpty()) {
                appendLog(QStringLiteral(
                    "FAILED: %1 is built against Intel MPI, but the Intel MPI "
                    "launcher (mpiexec) was not found.\nInstall the runtime "
                    "once - no administrator rights needed:\n"
                    "    python -m pip install --user impi-rt\n").arg(exe));
                j.state = Job::Failed;
                refreshRow(current_);
                startNextJob();
                return;
            }
            program = impiexec;
        }
        args << QStringLiteral("-n") << QString::number(ranks) << exe;
    } else {
        program = exe;
    }
    args << j.deck << (QStringLiteral("--output-dir=") + j.outdir);
    // Always pass the thread count: without the option an OpenMP-enabled
    // flow defaults to 2 threads per process, so "1" must be explicit.
    args << (QStringLiteral("--threads-per-process=") + QString::number(threads));
    if (tuningChk_ && tuningChk_->isChecked())
        args << QStringLiteral("--enable-tuning=true");
    const QString extra = extraEdit_->text().trimmed();
    if (!extra.isEmpty())
        args << extra.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);

    appendLog(QStringLiteral("\n==================== job %1 ====================\n"
                             "%2 %3\noutput directory: %4\n\n")
                  .arg(deckInfo.fileName(), program, args.join(QLatin1Char(' ')), j.outdir));

    j.state = Job::Running;
    j.ranExe = exe;
    j.progressDays = j.totalDays = 0.0;
    lineBuf_.clear();
    jobTimer_.start();
    refreshRow(current_);

    const QString runSmspec = j.outdir + '/'
        + flowgui::outputBaseName(j.outdir, deckInfo.completeBaseName())
                            + QStringLiteral(".SMSPEC");
#ifdef FLOWGUI_HAVE_SUMMARY
    if (summary_)
        summary_->addCase(deckInfo.completeBaseName(), runSmspec);
#endif
#ifdef FLOWGUI_HAVE_3D
    // Tell the 3D tab this case's output is being written, so it leaves the
    // restart file alone until the run ends. The summary tab is not told: it
    // reads SMSPEC/UNSMRY, which flow appends to and which are what make a run
    // watchable while it is in progress.
    if (viewer3D_) viewer3D_->setRunningCase(runSmspec);
#endif

    proc_ = new QProcess(this);
    proc_->setProcessChannelMode(QProcess::MergedChannels);
    // An Intel MPI build needs impi.dll, which pip installs into the user's
    // profile rather than anywhere Windows searches; this puts it on PATH for
    // the child only. A no-op for an MS-MPI build.
    proc_->setProcessEnvironment(flowgui::simulatorEnvironment());
    proc_->setWorkingDirectory(deckInfo.absolutePath());
#if !defined(Q_OS_WIN)
    proc_->setChildProcessModifier([] { ::setpgid(0, 0); });
#endif
    connect(proc_, &QProcess::readyRead, this, [this] {
        const QString text = QString::fromLocal8Bit(proc_->readAll());
        appendLog(text);
        parseProgress(text);
    });
    connect(proc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        appendLog(QStringLiteral("FAILED to start: %1\n").arg(proc_->errorString()));
    });
    connect(proc_, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus st) {
        if (current_ >= 0 && current_ < jobs_.size()) {
            Job& jj = jobs_[current_];
            jj.elapsedMs = jobTimer_.elapsed();
            jj.exitCode  = code;
            jj.state = (st == QProcess::CrashExit) ? Job::Stopped
                       : (code == 0) ? Job::Done : Job::Failed;
            {
                const QFileInfo di(jj.deck);
                const QString smspec = jj.outdir + '/'
                    + flowgui::outputBaseName(jj.outdir, di.completeBaseName())
                                     + QStringLiteral(".SMSPEC");
                // The run is over, so both tabs reload the case in full,
                // whichever way it ended: whatever they were showing was at
                // best a partial view of a file still being written, and a
                // stopped or failed run still leaves the steps it did write,
                // which are worth looking at.
#ifdef FLOWGUI_HAVE_3D
                if (viewer3D_) {
                    // Release it first - a reopen that still thinks the case is
                    // being written would skip the restart file it is there for.
                    viewer3D_->setRunningCase(QString());
                    viewer3D_->caseFinished(smspec);
                }
#endif
#ifdef FLOWGUI_HAVE_SUMMARY
                if (summary_) summary_->caseFinished(smspec);
#endif
                // ... but only a clean exit counts as the run to offer on the
                // next start; a failed one is not where anybody wants to resume.
                if (jj.state == Job::Done) lastFinishedSmspec_ = smspec;
            }
            appendLog(QStringLiteral("\n---- job finished, exit code %1%2, %3 ----\n")
                          .arg(code)
                          .arg(st == QProcess::CrashExit ? QStringLiteral(" (terminated)") : QString())
                          .arg(fmtDuration(jj.elapsedMs)));
            refreshRow(current_);
        }
        proc_->deleteLater();
        proc_ = nullptr;
        startNextJob();
    });
    connect(proc_, &QProcess::started, this, [this] {
        exemptFromPowerThrottling(proc_->processId());
    });
    proc_->start(program, args);
}

void FlowGuiWindow::killCurrentTree()
{
    if (!proc_ || proc_->state() == QProcess::NotRunning) return;
#ifdef Q_OS_WIN
    QProcess::startDetached(QStringLiteral("taskkill"),
        { QStringLiteral("/PID"), QString::number(proc_->processId()),
          QStringLiteral("/T"), QStringLiteral("/F") });
#else
    ::kill(-static_cast<pid_t>(proc_->processId()), SIGKILL);
#endif
}

void FlowGuiWindow::stopCurrentJob()
{
    aborted_ = true;
    if (!proc_ || proc_->state() == QProcess::NotRunning) return;
    appendLog(QStringLiteral("\n*** stopping current job and aborting the queue ***\n"));
    killCurrentTree();
}

void FlowGuiWindow::skipCurrentJob()
{
    if (!proc_ || proc_->state() == QProcess::NotRunning) return;
    appendLog(QStringLiteral("\n*** skipping current job, continuing with the queue ***\n"));
    killCurrentTree();
    // aborted_ stays false: the finished handler marks this job Stopped and
    // startNextJob() moves on to the next queued deck.
}

void FlowGuiWindow::validateSelectedDeck()
{
    if (vproc_) {
        QMessageBox::information(this, QLatin1String(kAppName),
            QStringLiteral("A validation is already running."));
        return;
    }
    const int row = jobTable_->currentRow();
    if (row < 0 || row >= jobs_.size()) {
        QMessageBox::information(this, QLatin1String(kAppName),
            QStringLiteral("Select a deck in the queue to validate."));
        return;
    }
    if (!flushDeckEdits()) return;   // validate what is on disk, not a stale copy
    // The simulator the deck runs with: flow_comp checks a compositional deck.
    Job& vj = jobs_[row];
    if (vj.state != Job::Running) {
        detectKind(vj, true);
        refreshSimColumn(row);
    }
    const SimChoice sim = simulatorFor(vj);
    if (!sim.found) {
        QMessageBox::information(this, QLatin1String(kAppName),
            simulatorMode() == SimMode::Custom
                ? QStringLiteral("The simulator given in the Simulator field does "
                                 "not exist:\n%1").arg(currentSimulator())
                : QStringLiteral("No %1 executable was found next to this program, "
                                 "and this deck needs it.").arg(sim.name));
        return;
    }

    const QString deck = vj.deck;
    const QString out  = QDir::temp().filePath(QStringLiteral("flowgui_validate"));
    QDir().mkpath(out);

    appendLog(QStringLiteral("\n==== validating %1 with %2 (parse + init only) ====\n")
                  .arg(QFileInfo(deck).fileName(), sim.name));
    vproc_ = new QProcess(this);
    vproc_->setProcessChannelMode(QProcess::MergedChannels);
    vproc_->setProcessEnvironment(flowgui::simulatorEnvironment());
    vproc_->setWorkingDirectory(QFileInfo(deck).absolutePath());
    connect(vproc_, &QProcess::readyRead, this, [this] {
        appendLog(QString::fromLocal8Bit(vproc_->readAll()));
    });
    connect(vproc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        appendLog(QStringLiteral("validation FAILED to start: %1\n").arg(vproc_->errorString()));
    });
    connect(vproc_, &QProcess::finished, this, [this, deck](int code, QProcess::ExitStatus) {
        appendLog(code == 0
            ? QStringLiteral("==== %1: deck validates OK ====\n").arg(QFileInfo(deck).fileName())
            : QStringLiteral("==== %1: validation FAILED (exit %2) - see messages above ====\n")
                  .arg(QFileInfo(deck).fileName()).arg(code));
        vproc_->deleteLater();
        vproc_ = nullptr;
    });
    connect(vproc_, &QProcess::started, this, [this] {
        exemptFromPowerThrottling(vproc_->processId());
    });
    vproc_->start(sim.exe, { deck,
                              QStringLiteral("--enable-dry-run=true"),
                              QStringLiteral("--output-dir=") + out,
                              QStringLiteral("--threads-per-process=1") });
}

// ---------------------------------------------------------------------------
void FlowGuiWindow::openJobFolder(int row)
{
    if (row < 0 || row >= jobs_.size()) return;
    const QString d = jobs_[row].outdir.isEmpty()
        ? QFileInfo(jobs_[row].deck).absolutePath() : jobs_[row].outdir;
    QDesktopServices::openUrl(QUrl::fromLocalFile(d));
}

// The queue rows the user has selected, in the order they appear. Falls back to
// the current row so a plain click, which selects nothing on some styles, still
// acts on what the user is looking at.
QList<int> FlowGuiWindow::selectedJobRows() const
{
    QList<int> rows;
    const auto sel = jobTable_->selectionModel()->selectedRows();
    for (const QModelIndex& i : sel)
        if (i.row() >= 0 && i.row() < jobs_.size()) rows << i.row();
    std::sort(rows.begin(), rows.end());
    if (rows.isEmpty()) {
        const int r = jobTable_->currentRow();
        if (r >= 0 && r < jobs_.size()) rows << r;
    }
    return rows;
}

void FlowGuiWindow::copySelectedJobPaths(bool outputDir)
{
    QStringList out;
    for (int r : selectedJobRows()) {
        const QString p = outputDir ? jobs_[r].outdir : jobs_[r].deck;
        if (!p.isEmpty()) out << QDir::toNativeSeparators(p);
    }
    if (out.isEmpty()) return;
    // One per line, so a multi-row copy pastes as a list rather than a run-on
    // string. Native separators: this is going somewhere outside the GUI.
    // No confirmation shown - this window has no status bar, and asking for one
    // would add a strip to the bottom of it; a silent copy is what Ctrl+C does
    // everywhere else anyway.
    QApplication::clipboard()->setText(out.join(QLatin1Char('\n')));
}

void FlowGuiWindow::viewJobFile(int row, const QString& ext)
{
    if (row < 0 || row >= jobs_.size()) return;
    const Job& j = jobs_[row];
    const QFileInfo deckInfo(j.deck);
    const QString dir = j.outdir.isEmpty() ? deckInfo.absolutePath() : j.outdir;
    // flow upper-cases the case name, so the report is not necessarily
    // spelled the way the deck is - View PRT would otherwise report a
    // missing file for a run that wrote one.
    const QString prt = dir + '/'
        + flowgui::outputBaseName(dir, deckInfo.completeBaseName()) + '.' + ext;
    QFile f(prt);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::information(this, QLatin1String(kAppName),
            QStringLiteral("No %1 file yet at\n%2")
                .arg(ext, QDir::toNativeSeparators(prt)));
        return;
    }
    constexpr qint64 kMax = 8 * 1024 * 1024;   // show at most the last 8 MB
    if (f.size() > kMax) f.seek(f.size() - kMax);
    const QString text = QString::fromLocal8Bit(f.readAll());

    // One viewer per file. Pressing View DBG again used to stack a second
    // window on the first, and the useful one was then whichever happened to
    // be on top. Reread the file into the open window and bring that forward
    // instead: a run appends to its report, so what a second press is usually
    // after is the part that has arrived since - and rereading here means the
    // View button doubles as the refresh this window did not have.
    const QString viewerKey = flowgui::normalizeCasePath(prt);
    if (auto* open = reportViewers_.value(viewerKey)) {
        if (auto* view = open->findChild<QPlainTextEdit*>()) {
            // Stay where the reader was. Following the tail is the common
            // case, so a view already at the end follows the new end.
            auto* sb = view->verticalScrollBar();
            const bool atEnd = sb->value() == sb->maximum();
            const int  where = sb->value();
            view->setPlainText(text);
            if (atEnd) view->moveCursor(QTextCursor::End);
            else       sb->setValue(std::min(where, sb->maximum()));
        }
        if (open->isMinimized()) open->showNormal();   // but leave a maximised
        open->raise();                                 // window maximised
        open->activateWindow();
        return;
    }

    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    // A plain window, not a dialog: a report is read for a long time, next to
    // the plot it explains, and a window manager gives a Qt::Dialog no
    // maximise - which is exactly what a 135-column fixed-width report wants,
    // vertically most of all.
    dlg->setWindowFlags(Qt::Window);
    dlg->setWindowTitle(QFileInfo(prt).fileName());
    reportViewers_.insert(viewerKey, dlg);
    connect(dlg, &QObject::destroyed, this,
            [this, viewerKey] { reportViewers_.remove(viewerKey); });
    auto* lay = new QVBoxLayout(dlg);

    auto* view = new QPlainTextEdit;
    view->setReadOnly(true);
    view->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    // A PRT or DBG file is a fixed-width report: its tables and its columns of
    // numbers line up only as long as a line is left as one line. Wrapping -
    // which is what a QPlainTextEdit does by default - folds the overflow into
    // the next row and takes the table apart. Scroll sideways instead.
    view->setLineWrapMode(QPlainTextEdit::NoWrap);
    view->setPlainText(text);
    view->moveCursor(QTextCursor::End);

    // ... and open wide enough that there is usually nothing to scroll to.
    // 136 columns: flow's report lines run to 135 (measured across a PRT and a
    // DBG - the old fixed 900 px showed about 110, and two lines in three were
    // over 100, which is why so much of the file arrived folded). Asking in
    // columns rather than pixels also survives a change of font size. Clamped
    // to the screen, since 136 columns of a large font need not fit one.
    const QFontMetrics fm(view->font());
    const int wantW = fm.horizontalAdvance(QString(136, QLatin1Char('0')))
                    + view->verticalScrollBar()->sizeHint().width() + 48;
    const QRect avail = dlg->screen() ? dlg->screen()->availableGeometry()
                                      : QRect(0, 0, 1280, 800);
    dlg->resize(std::min(wantW, avail.width() * 95 / 100),
                std::min(700,   avail.height() * 90 / 100));

    // A window the user has sized is a window they sized on purpose; remember
    // it, so the next PRT opens the way the last one was left.
    {
        const QByteArray geo = QSettings().value(QStringLiteral("viewer/geometry"))
                                   .toByteArray();
        if (!geo.isEmpty()) dlg->restoreGeometry(geo);
    }
    connect(dlg, &QDialog::finished, dlg, [dlg] {
        QSettings().setValue(QStringLiteral("viewer/geometry"), dlg->saveGeometry());
    });

    // search row: free text (Enter/Find = next match, wraps) and a
    // jump-to-problems button cycling through Error/Warning/Problem lines
    auto* srow = new QHBoxLayout;
    auto* searchEdit = new QLineEdit;
    // Name the file being searched: this same viewer shows the DBG too.
    searchEdit->setPlaceholderText(QStringLiteral("search in %1...").arg(ext));
    auto* bfind = new QPushButton(QStringLiteral("Find next"));
    auto* bprob = new QPushButton(QStringLiteral("Next problem"));
    // Off by default - see the NoWrap above - but a long unbroken message is
    // easier to read folded, and that is a per-look-at preference.
    auto* wrapChk = new QCheckBox(QStringLiteral("wrap"));
    wrapChk->setToolTip(QStringLiteral(
        "fold long lines into the window.\n\n"
        "Off (the default) keeps every line whole, which is what makes the "
        "report's tables and columns line up; scroll sideways to follow one."));
    connect(wrapChk, &QCheckBox::toggled, view, [view](bool on) {
        view->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth
                                 : QPlainTextEdit::NoWrap);
    });
    srow->addWidget(searchEdit, 1);
    srow->addWidget(bfind);
    srow->addWidget(bprob);
    srow->addWidget(wrapChk);
    lay->addLayout(srow);
    lay->addWidget(view);

    auto findWrapped = [view](auto&& needle) {
        if (!view->find(needle)) {                 // wrap to the top once
            view->moveCursor(QTextCursor::Start);
            view->find(needle);
        }
    };
    auto doFind = [findWrapped, searchEdit] {
        const QString t = searchEdit->text();
        if (!t.isEmpty()) findWrapped(t);
    };
    connect(bfind, &QPushButton::clicked, view, doFind);
    connect(searchEdit, &QLineEdit::returnPressed, view, doFind);
    connect(bprob, &QPushButton::clicked, view, [findWrapped] {
        findWrapped(QRegularExpression(QStringLiteral("\\b(Error|Warning|Problem)\\b"),
                                       QRegularExpression::CaseInsensitiveOption));
    });

    dlg->show();
    searchEdit->setFocus();
}

// ---------------------------------------------------------------------------
// Projects: a human-readable .opmproj JSON file holding the deck queue, the
// run options (ranks/threads/output/extra args) and the Results-tab cases.
void FlowGuiWindow::updateWindowTitle()
{
    QString t = QStringLiteral("OPM Flow GUI");
    if (!projectPath_.isEmpty())
        t += QStringLiteral("  -  ") + QFileInfo(projectPath_).fileName();
    setWindowTitle(t);
}

void FlowGuiWindow::newProject()
{
    if (proc_) { QMessageBox::information(this, QLatin1String(kAppName),
        QStringLiteral("Stop the running queue first.")); return; }
    jobs_.clear();
    jobTable_->setRowCount(0);
    current_ = -1;
#ifdef FLOWGUI_HAVE_SUMMARY
    if (summary_) summary_->clearCases();
#endif
    projectPath_.clear();
    updateWindowTitle();
    appendLog(QStringLiteral("\nnew project - queue and cases cleared\n"));
}

void FlowGuiWindow::openProject()
{
    if (proc_) { QMessageBox::information(this, QLatin1String(kAppName),
        QStringLiteral("Stop the running queue first.")); return; }
    QSettings s(QStringLiteral("OPM"), QLatin1String(kAppName));
    const QString f = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open project"),
        flowgui::startDir(QStringLiteral("project"), projectPath_),
        QStringLiteral("OPM Flow GUI project (*.opmproj);;All files (*)"));
    if (f.isEmpty()) return;
    if (readProject(f)) {
        projectPath_ = f;
        flowgui::rememberDir(QStringLiteral("project"), f);
        updateWindowTitle();
    }
}

void FlowGuiWindow::saveProject()
{
    if (projectPath_.isEmpty()) { saveProjectAs(); return; }
    if (writeProject(projectPath_))
        appendLog(QStringLiteral("project saved: %1\n")
                      .arg(QDir::toNativeSeparators(projectPath_)));
}

void FlowGuiWindow::saveProjectAs()
{
    QSettings s(QStringLiteral("OPM"), QLatin1String(kAppName));
    QString f = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save project as"),
        flowgui::startDir(QStringLiteral("project"), projectPath_),
        QStringLiteral("OPM Flow GUI project (*.opmproj)"));
    if (f.isEmpty()) return;
    if (!f.endsWith(QStringLiteral(".opmproj"), Qt::CaseInsensitive))
        f += QStringLiteral(".opmproj");
    if (writeProject(f)) {
        projectPath_ = f;
        flowgui::rememberDir(QStringLiteral("project"), f);
        updateWindowTitle();
        appendLog(QStringLiteral("project saved: %1\n").arg(QDir::toNativeSeparators(f)));
    }
}

// The queue as it stands: the decks, plus where each finished job wrote and
// how it ended, so "Open folder" and "View PRT" still reach its output after
// a restart. A job that was still running is stored as queued - it is not
// running any more by the time this is read back.
QJsonArray FlowGuiWindow::jobsState() const
{
    static const char* kState[] = { "queued", "queued", "done", "failed", "stopped" };
    QJsonArray arr;
    for (const Job& j : jobs_) {
        QJsonObject o;
        o[QStringLiteral("deck")]   = QDir::fromNativeSeparators(j.deck);
        o[QStringLiteral("outdir")] = QDir::fromNativeSeparators(j.outdir);
        o[QStringLiteral("state")]  = QLatin1String(kState[j.state]);
        if (j.elapsedMs > 0) o[QStringLiteral("elapsedMs")] = double(j.elapsedMs);
        if (j.state == Job::Failed) o[QStringLiteral("exitCode")] = j.exitCode;
        // What a finished job ran with, so the Simulator column still says.
        if (j.state != Job::Queued && j.state != Job::Running && !j.ranExe.isEmpty())
            o[QStringLiteral("simulator")] = QDir::fromNativeSeparators(j.ranExe);
        arr.append(o);
    }
    return arr;
}

void FlowGuiWindow::restoreJobs(const QJsonArray& jobs)
{
    QStringList decks;
    QVector<Job> meta;
    for (const auto& v : jobs) {
        const QJsonObject o = v.toObject();
        const QString deck =
            QDir::toNativeSeparators(o[QStringLiteral("deck")].toString());
        if (deck.isEmpty() || !QFileInfo::exists(deck)) continue;
        Job j;
        j.deck      = deck;
        j.outdir    = QDir::toNativeSeparators(o[QStringLiteral("outdir")].toString());
        j.elapsedMs = qint64(o[QStringLiteral("elapsedMs")].toDouble(0));
        j.exitCode  = o[QStringLiteral("exitCode")].toInt(0);
        j.ranExe    = QDir::toNativeSeparators(o[QStringLiteral("simulator")].toString());
        const QString st = o[QStringLiteral("state")].toString();
        j.state = st == QLatin1String("done")    ? Job::Done
                : st == QLatin1String("failed")  ? Job::Failed
                : st == QLatin1String("stopped") ? Job::Stopped
                                                 : Job::Queued;
        decks << deck;
        meta.append(j);
    }
    const int base = jobs_.size();
    addDecks(decks);                       // builds the rows
    for (int i = 0; i < meta.size() && base + i < jobs_.size(); ++i) {
        Job& j = jobs_[base + i];
        j.outdir    = meta[i].outdir;
        j.state     = meta[i].state;
        j.elapsedMs = meta[i].elapsedMs;
        j.exitCode  = meta[i].exitCode;
        j.ranExe    = meta[i].ranExe;
        refreshRow(base + i);
    }
}

QJsonObject FlowGuiWindow::collectUiState() const
{
    QJsonObject ui;
    ui[QStringLiteral("activeTab")] = tabs_ ? tabs_->currentIndex() : 0;
#ifdef FLOWGUI_HAVE_SUMMARY
    if (summary_) ui[QStringLiteral("summary")] = summary_->uiState();
#endif
#ifdef FLOWGUI_HAVE_3D
    if (viewer3D_) ui[QStringLiteral("viewer3d")] = viewer3D_->uiState();
#endif
    if (deckEd_) ui[QStringLiteral("deckEditor")] = deckEd_->uiState();
    return ui;
}

void FlowGuiWindow::restoreUiState(const QJsonObject& ui)
{
    if (ui.isEmpty()) return;
#ifdef FLOWGUI_HAVE_SUMMARY
    // The plot first: the 3D tab mirrors its case list, so the case a
    // restored 3D view asks for only exists once this has run.
    if (summary_)
        summary_->restoreUiState(ui[QStringLiteral("summary")].toObject());
#endif
#ifdef FLOWGUI_HAVE_3D
    if (viewer3D_)
        viewer3D_->restoreUiState(ui[QStringLiteral("viewer3d")].toObject());
#endif
    if (deckEd_)
        deckEd_->restoreUiState(ui[QStringLiteral("deckEditor")].toObject());
    if (tabs_ && ui.contains(QStringLiteral("activeTab"))) {
        const int t = ui[QStringLiteral("activeTab")].toInt(0);
        if (t >= 0 && t < tabs_->count()) tabs_->setCurrentIndex(t);
    }
}

bool FlowGuiWindow::writeProject(const QString& path)
{
    QJsonObject root;
    root[QStringLiteral("format")]  = QStringLiteral("opm-flow-gui-project");
    // 2 added the queue's per-job outcome and the "ui" section; a version 1
    // file still opens, and version 1 readers still find "decks" and "cases".
    root[QStringLiteral("version")] = 2;

    QJsonArray decks;
    for (const Job& j : jobs_) decks.append(QDir::fromNativeSeparators(j.deck));
    root[QStringLiteral("decks")] = decks;
    root[QStringLiteral("jobs")]  = jobsState();
    root[QStringLiteral("ui")]    = collectUiState();

    root[QStringLiteral("ranks")]      = ranksSpin_->value();
    root[QStringLiteral("threads")]    = threadsSpin_->value();
    root[QStringLiteral("outputMode")] = outdirMode_->currentIndex();
    root[QStringLiteral("outputDir")]  = QDir::fromNativeSeparators(outdirEdit_->text());
    root[QStringLiteral("extraOptions")] = extraEdit_->text();
    root[QStringLiteral("tuning")]     = tuningChk_->isChecked();
    root[QStringLiteral("simulatorMode")] = simModeKey(simulatorMode());
    root[QStringLiteral("simulator")]  = QDir::fromNativeSeparators(currentSimulator());
    QJsonArray sims;
    for (const QString& p : simulators()) sims.append(QDir::fromNativeSeparators(p));
    root[QStringLiteral("simulators")] = sims;

#ifdef FLOWGUI_HAVE_SUMMARY
    if (summary_) {
        QJsonArray cases;
        for (const auto& c : summary_->caseInfos()) {
            QJsonObject o;
            o[QStringLiteral("label")]   = c.label;
            o[QStringLiteral("path")]    = QDir::fromNativeSeparators(c.path);
            o[QStringLiteral("checked")] = c.checked;
            cases.append(o);
        }
        root[QStringLiteral("cases")] = cases;
    }
#endif

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QLatin1String(kAppName),
            QStringLiteral("Could not write %1").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        QMessageBox::warning(this, QLatin1String(kAppName),
            QStringLiteral("Could not write %1").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    return true;
}

bool FlowGuiWindow::readProject(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QLatin1String(kAppName),
            QStringLiteral("Could not open %1").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &perr);
    const QJsonObject root = doc.object();
    if (perr.error != QJsonParseError::NoError ||
        root[QStringLiteral("format")].toString() != QLatin1String("opm-flow-gui-project")) {
        QMessageBox::warning(this, QLatin1String(kAppName),
            QStringLiteral("%1 is not an OPM Flow GUI project file")
                .arg(QFileInfo(path).fileName()));
        return false;
    }

    // replace the queue
    jobs_.clear();
    jobTable_->setRowCount(0);
    current_ = -1;
    int missingDecks = 0;
    // Version 2 carries a per-job record (output directory and outcome);
    // version 1 only the deck paths.
    const QJsonArray jobArr = root[QStringLiteral("jobs")].toArray();
    QStringList deckFiles;
    if (!jobArr.isEmpty()) {
        for (const auto& v : jobArr)
            if (!QFileInfo::exists(v.toObject()[QStringLiteral("deck")].toString()))
                ++missingDecks;
    } else {
        for (const auto& v : root[QStringLiteral("decks")].toArray()) {
            const QString d = v.toString();
            if (QFileInfo::exists(d)) deckFiles << d; else ++missingDecks;
        }
    }

    // options
    ranksSpin_->setValue(root[QStringLiteral("ranks")].toInt(1));
    threadsSpin_->setValue(root[QStringLiteral("threads")].toInt(1));
    outdirMode_->setCurrentIndex(root[QStringLiteral("outputMode")].toInt(0));
    outdirEdit_->setText(QDir::toNativeSeparators(root[QStringLiteral("outputDir")].toString()));
    outdirEdit_->setEnabled(outdirMode_->currentIndex() == 1);
    extraEdit_->setText(root[QStringLiteral("extraOptions")].toString());
    tuningChk_->setChecked(root[QStringLiteral("tuning")].toBool(false));
    QStringList sims;
    for (const auto& v : root[QStringLiteral("simulators")].toArray())
        sims << QDir::toNativeSeparators(v.toString());
    if (sims.isEmpty()) sims = simulators();      // a version 1 file has none
    const QString sim = QDir::toNativeSeparators(root[QStringLiteral("simulator")].toString());
    setSimulators(sims, sim,
                  simModeFromKey(root[QStringLiteral("simulatorMode")].toString(), sim));
    updateSimulatorAge();

    // The queue first: adding a deck auto-registers a case when the deck has
    // output beside it, which the restored case list below then overrides.
    if (!jobArr.isEmpty()) restoreJobs(jobArr);
    else                   addDecks(deckFiles);
    const int deckCount = jobs_.size();

    // Cases. A version 2 file carries them inside "ui" together with the rest
    // of the plot setup; "cases" at the root is what version 1 wrote (and is
    // still written, so an older flow-gui can read this file).
    int missingCases = 0;
    const QJsonObject ui = root[QStringLiteral("ui")].toObject();
    const QJsonArray rootCases = root[QStringLiteral("cases")].toArray();
    for (const auto& v : rootCases)
        if (!QFileInfo::exists(v.toObject()[QStringLiteral("path")].toString()))
            ++missingCases;
    if (!ui.isEmpty()) {
        restoreUiState(ui);
    } else {
#ifdef FLOWGUI_HAVE_SUMMARY
        if (summary_) {
            summary_->clearCases();
            for (const auto& v : rootCases) {
                const QJsonObject o = v.toObject();
                const QString p = o[QStringLiteral("path")].toString();
                if (!QFileInfo::exists(p)) continue;
                summary_->addCase(o[QStringLiteral("label")].toString(), p,
                                  o[QStringLiteral("checked")].toBool(true));
            }
        }
#endif
    }

    QString msg = QStringLiteral("\nproject loaded: %1 (%2 decks, %3 cases")
        .arg(QFileInfo(path).fileName())
        .arg(deckCount)
        .arg(rootCases.size() - missingCases);
    if (missingDecks) msg += QStringLiteral("; %1 missing deck(s) skipped").arg(missingDecks);
    if (missingCases) msg += QStringLiteral("; %1 missing case(s) skipped").arg(missingCases);
    appendLog(msg + QStringLiteral(")\n"));
    return true;
}

void FlowGuiWindow::notifyQueueDone(int okCount, int failCount)
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) { QApplication::beep(); return; }
    if (!tray_) {
        // The application's own icon, not a letter drawn on a blue square: a
        // notification is the one place the program speaks up while the user
        // is looking at something else, so it should be recognisably this
        // program. windowIcon() is the compiled-in set, so it has a size to
        // give whatever the tray asks for.
        tray_ = new QSystemTrayIcon(QApplication::windowIcon(), this);
        // Clicking the notification brings the window up and opens the last
        // finished case in the Results tab.
        connect(tray_, &QSystemTrayIcon::messageClicked, this, [this] {
            showNormal(); raise(); activateWindow();
#ifdef FLOWGUI_HAVE_SUMMARY
            if (summary_ && !lastFinishedSmspec_.isEmpty()) {
                summary_->addCase(QFileInfo(lastFinishedSmspec_).completeBaseName(),
                                  lastFinishedSmspec_);
                summary_->activateCase(lastFinishedSmspec_);
                tabs_->setCurrentWidget(summary_);
            }
#endif
        });
    }
    tray_->show();
    tray_->showMessage(QStringLiteral("OPM Flow"),
        QStringLiteral("Queue complete: %1 ok, %2 failed").arg(okCount).arg(failCount),
        failCount ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information,
        10000);
}
