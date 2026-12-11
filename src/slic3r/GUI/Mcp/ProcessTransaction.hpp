#pragma once
namespace Slic3r { namespace GUI { namespace Mcp {
// Snapshot ownership stays with the native caller (config AND callback bookkeeping).
// A late failure is not a clean rejection: caches/UI may already have been invalidated.
enum class ProcessTransaction { Applied, Restored, Indeterminate };
template<class Apply, class Restore, class Check>
ProcessTransaction process_transaction(Apply apply, Restore restore, Check restored)
{
    try { apply(); return ProcessTransaction::Applied; }
    catch (...) {
        try { restore(); return restored() ? ProcessTransaction::Restored : ProcessTransaction::Indeterminate; }
        catch (...) { return ProcessTransaction::Indeterminate; }
    }
}
}}}
