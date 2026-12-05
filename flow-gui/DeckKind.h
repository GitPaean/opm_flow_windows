/*
  DeckKind - which OPM simulator a deck is written for, read from its RUNSPEC
  section by the same rule the simulators use.

  Copyright (C) 2026 SINTEF Digital, Mathematics & Cybernetics

  Part of the opm_flow_windows harness; GPL v3+ (see repository LICENSE).
*/
#pragma once

#include <QString>

namespace flowgui {

// What a deck's RUNSPEC asks for. OPM's own rule (Runspec::compositional()):
// a deck is compositional when it sets COMPS and is not a CO2STORE or H2STORE
// case - those carry COMPS too, for the storage model's components, and are
// run by flow.
//
// One deck can hold both setups, each fenced off from the other simulator:
// flow drops SKIP100 ... ENDSKIP blocks and flow_comp drops SKIP300 ...
// ENDSKIP blocks (both drop SKIP ... ENDSKIP), so the two readings are kept
// apart.
struct DeckKind
{
    enum Kind { Unknown, BlackOil, Compositional };

    Kind kind  = Unknown;   // as flow reads the deck; what "auto" goes by
    int  comps = 0;         // COMPS in that reading (0 = not set)
    // Black oil as flow reads it, compositional as flow_comp reads it (COMPS
    // inside a SKIP100 block): either simulator can run the deck.
    bool alsoCompositional = false;
    int  compComps = 0;     // COMPS as flow_comp reads the deck
    QString storage;        // "CO2STORE" or "H2STORE" when the deck sets one
    QString error;          // why the deck could not be read (kind == Unknown)
    QString warning;        // read, but an INCLUDE could not be followed

    bool compositional() const { return kind == Compositional; }
};

// Scan the deck's RUNSPEC section, following INCLUDE files, up to the next
// section keyword. Cheap: RUNSPEC is a few lines at the top of a deck.
DeckKind detectDeckKind(const QString& deckPath);

} // namespace flowgui
