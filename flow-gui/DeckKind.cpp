/*
  Copyright (C) 2026 SINTEF Digital, Mathematics & Cybernetics

  DeckKind implementation. Part of the opm_flow_windows harness;
  GPL v3+ (see repository LICENSE).
*/
#include "DeckKind.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

namespace flowgui {
namespace {

// A keyword name as OPM's parser accepts one (ParserKeyword::validDeckName):
// an upper-case letter, then up to seven letters, digits, '_', '-' or '+'.
// Matching whole names is what keeps COMPSEGS from passing for COMPS.
bool isDeckKeyword(const QString& t)
{
    if (t.isEmpty() || t.size() > 8) return false;
    const auto upper = [](QChar c) { return c >= QLatin1Char('A') && c <= QLatin1Char('Z'); };
    const auto other = [upper](QChar c) {
        return upper(c) || (c >= QLatin1Char('a') && c <= QLatin1Char('z'))
            || (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
            || c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char('+');
    };
    if (!upper(t.at(0))) return false;
    for (int i = 1; i < t.size(); ++i)
        if (!other(t.at(i))) return false;
    return true;
}

// The line without its "--" comment (a "--" inside quotes is text).
QString stripComment(const QString& line)
{
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (c == QLatin1Char('\''))
            quoted = !quoted;
        else if (!quoted && c == QLatin1Char('-') && i + 1 < line.size()
                 && line.at(i + 1) == QLatin1Char('-'))
            return line.left(i);
    }
    return line;
}

// The first whitespace-separated token, and what follows it.
QString firstToken(const QString& s, QString* rest)
{
    int i = 0;
    while (i < s.size() && !s.at(i).isSpace()) ++i;
    *rest = s.mid(i).trimmed();
    return s.left(i);
}

bool endsRunspec(const QString& kw)
{
    static const QStringList sections = {
        QStringLiteral("GRID"),     QStringLiteral("EDIT"),    QStringLiteral("PROPS"),
        QStringLiteral("REGIONS"),  QStringLiteral("SOLUTION"), QStringLiteral("SUMMARY"),
        QStringLiteral("SCHEDULE"), QStringLiteral("END")
    };
    return sections.contains(kw);
}

// One simulator's view of the deck: the skip blocks it drops, whether it is
// inside one now, and what it has seen of RUNSPEC so far.
struct Reading
{
    QString skipKeyword;    // SKIP100 for flow, SKIP300 for flow_comp
    bool inSkip   = false;
    bool hasComps = false;
    int  comps    = 0;
    bool co2store = false;
    bool h2store  = false;

    bool compositional() const { return hasComps && !co2store && !h2store; }

    // Take a keyword in. False when this reading drops it: inside a block it
    // skips (where only ENDSKIP counts), or the skip keywords themselves.
    bool step(const QString& kw)
    {
        if (inSkip) {
            if (kw == QLatin1String("ENDSKIP")) inSkip = false;
            return false;
        }
        if (kw == QLatin1String("SKIP") || kw == skipKeyword) {
            inSkip = true;
            return false;
        }
        return kw != QLatin1String("ENDSKIP");
    }
};

class RunspecScanner
{
public:
    explicit RunspecScanner(const QString& deck)
        : root_(QFileInfo(deck).absoluteDir()) {}

    Reading flow { QStringLiteral("SKIP100") };
    Reading comp { QStringLiteral("SKIP300") };
    QString warning;

    // False when the file could not be opened.
    bool scan(const QString& path, int depth)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return false;
        bool firstLine = true;
        while (!done_ && !f.atEnd()) {
            QByteArray raw = f.readLine(64 * 1024);
            budget_ -= raw.size();
            if (budget_ < 0) {
                note(QStringLiteral("stopped reading after 8 MB without reaching "
                                    "the end of RUNSPEC"));
                done_ = true;
                break;
            }
            if (firstLine && raw.startsWith("\xEF\xBB\xBF")) raw.remove(0, 3);
            firstLine = false;
            const QString s = stripComment(QString::fromLatin1(raw)).trimmed();
            if (s.isEmpty()) continue;

            const Expect e = expect_;
            expect_ = Expect::Keyword;
            if (e == Expect::Title) continue;   // the title, whatever it says
            if (e == Expect::Comps)   { compsRecord(s); continue; }
            if (e == Expect::Include) { includeRecord(s, depth); continue; }

            QString rest;
            const QString kw = firstToken(s, &rest);
            if (isDeckKeyword(kw)) keyword(kw, rest, depth);
        }
        return true;
    }

private:
    enum class Expect { Keyword, Title, Comps, Include };

    void keyword(const QString& kw, const QString& rest, int depth)
    {
        const bool flowSees = flow.step(kw);
        const bool compSees = comp.step(kw);
        if (!flowSees && !compSees) return;

        if (endsRunspec(kw)) {
            done_ = true;
        } else if (kw == QLatin1String("TITLE")) {
            expect_ = Expect::Title;
        } else if (kw == QLatin1String("COMPS")) {
            compsForFlow_ = flowSees;
            compsForComp_ = compSees;
            if (rest.isEmpty()) expect_ = Expect::Comps;
            else                compsRecord(rest);
        } else if (kw == QLatin1String("CO2STORE")) {
            if (flowSees) flow.co2store = true;
            if (compSees) comp.co2store = true;
        } else if (kw == QLatin1String("H2STORE")) {
            if (flowSees) flow.h2store = true;
            if (compSees) comp.h2store = true;
        } else if (kw == QLatin1String("INCLUDE")) {
            if (rest.isEmpty()) expect_ = Expect::Include;
            else                includeRecord(rest, depth);
        }
    }

    // "3 /": the number of components.
    void compsRecord(const QString& s)
    {
        int n = 0;
        for (int i = 0; i < s.size() && s.at(i).isDigit() && n < 100000; ++i)
            n = 10 * n + s.at(i).digitValue();
        for (Reading* r : { compsForFlow_ ? &flow : nullptr, compsForComp_ ? &comp : nullptr }) {
            if (!r) continue;
            r->hasComps = true;
            r->comps = n;
        }
    }

    // "'path/file.inc' /", relative to the main deck's folder (as OPM has it).
    void includeRecord(const QString& s, int depth)
    {
        QString p;
        if (s.startsWith(QLatin1Char('\''))) {
            const int end = s.indexOf(QLatin1Char('\''), 1);
            if (end < 0) return;
            p = s.mid(1, end - 1);
        } else {
            int i = 0;
            while (i < s.size() && !s.at(i).isSpace() && s.at(i) != QLatin1Char('/')) ++i;
            p = s.left(i);
        }
        p = p.trimmed();
        if (p.isEmpty()) return;
        if (p.contains(QLatin1Char('$'))) {
            note(QStringLiteral("INCLUDE through a PATHS alias not followed: %1").arg(p));
            return;
        }
        p.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (depth >= 8) {
            note(QStringLiteral("INCLUDE nested too deep: %1").arg(p));
            return;
        }
        const QString full = QDir::isAbsolutePath(p) ? p : root_.filePath(p);
        if (!scan(full, depth + 1))
            note(QStringLiteral("INCLUDE file not found: %1").arg(p));
    }

    void note(const QString& w)
    {
        if (warning.isEmpty()) warning = w;
    }

    QDir   root_;
    qint64 budget_ = 8 * 1024 * 1024;   // bytes; RUNSPEC is far smaller
    Expect expect_ = Expect::Keyword;
    bool   compsForFlow_ = false;       // the readings the pending COMPS is for
    bool   compsForComp_ = false;
    bool   done_ = false;               // RUNSPEC is over
};

} // namespace

DeckKind detectDeckKind(const QString& deckPath)
{
    DeckKind k;
    RunspecScanner sc(deckPath);
    if (!sc.scan(deckPath, 0)) {
        k.error = QFileInfo::exists(deckPath) ? QStringLiteral("the deck cannot be read")
                                              : QStringLiteral("the deck does not exist");
        return k;
    }
    k.kind  = sc.flow.compositional() ? DeckKind::Compositional : DeckKind::BlackOil;
    k.comps = sc.flow.hasComps ? sc.flow.comps : 0;
    k.alsoCompositional = !sc.flow.compositional() && sc.comp.compositional();
    k.compComps = sc.comp.hasComps ? sc.comp.comps : 0;
    if (sc.flow.co2store)     k.storage = QStringLiteral("CO2STORE");
    else if (sc.flow.h2store) k.storage = QStringLiteral("H2STORE");
    k.warning = sc.warning;
    return k;
}

} // namespace flowgui
