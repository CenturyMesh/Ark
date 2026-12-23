#pragma once
#include "ark/model.hpp"
#include "ark/motion_graph.hpp"
#include "ark/native_backend.hpp"
#include <string>
namespace ark {
// 049A explicit migration of 044B-048B documents whose authoring and journal hold
// inline baked frames. Every bake in the current authoring and in every journal
// state becomes a receipt; the journal is rebuilt as schema 2 with new digests and
// node ids, and the migration is recorded in its migrations list. The current
// frames are cached. The source document is never edited; failures throw
// HISTORY_MIGRATION_* and leave nothing changed.
struct DerivedBakeMigration {
    size_t nodes=0,states=0,payloadReferences=0,payloadBytes=0,blobsBefore=0,blobsAfter=0;
    size_t journalBytesBefore=0,journalBytesAfter=0,documentBytesBefore=0,documentBytesAfter=0,framesCached=0;
    std::string headBefore,headAfter,baselineBefore,baselineAfter;
};
Document migrateDerivedBakes(const Document& source,const arkjson::Value& actor,const std::string& motivation,const arkjson::Value& backup,DerivedBakeMigration& report);
// history_migrate_derived{path,expected_revision,confirm:true,motivation?,actor?}. path is the saved .ark
// document; the complete pre-migration document is first written beside it as
// <stem>.pre-049A.ark (or -2..-99, never overwriting) and reopened to verify it.
// The migration then replaces the session document and advances revision; saving stays explicit.
arkjson::Value historyMigrateDerivedTool(Document& document,u64& revision,const arkjson::Value& args);
// What one binary save writes to the optional derived section. Cached frames of
// current receipts come first: a document holds at most 2 MiB of them, while
// re-solving a large assembly before playback can take minutes. Saved geometry
// fills the remaining capacity in document order. Frames also lead the records,
// so a pack over its stored capacity drops geometry from the tail before frames.
struct DocumentDerivedSelection {
    DocumentDerivedPayloads records; // motions.entries baked-frame records, then geometry
    MotionDerivedReport motions;
    NativeDocumentResultsReport geometry; // capacity left after the frames
};
DocumentDerivedSelection selectDocumentDerived(const Document& document,size_t capacityBytes=maxDocumentDerivedBytes,size_t capacityEntries=maxDocumentDerivedEntries);
}
