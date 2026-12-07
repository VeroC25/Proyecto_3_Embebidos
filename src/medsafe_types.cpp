#include "medsafe_types.h"

namespace MedSafe {

const char* lidStateName(LidState state) {
    switch (state) {
        case LidState::CLOSED: return "CLOSED";
        case LidState::OPENING: return "OPENING";
        case LidState::OPEN: return "OPEN";
        case LidState::WARNING: return "WARNING";
        case LidState::CLOSING: return "CLOSING";
        case LidState::FAULT: return "FAULT";
    }
    return "FAULT";
}

} // namespace MedSafe
