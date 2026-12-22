#pragma once
#include "ark/model.hpp"
#include <functional>
#include <string>
namespace ark {
// 093D, collision_inspect{scope:design}: a read-only look at the finished design for the mistakes an author
// does not see: parts that touch nothing, parts inside each other, bodies never
// placed, duplicates, free parts among joints and motions that no longer apply.
// Findings are questions for the author, never proof of fit, strength or intent.
arkjson::Value designAudit(Document&,u64 revision,const arkjson::Value& args);
// What an image of the design would show: placed bodies, their geometry and
// poses. Appearance, metadata and parameters that change no body do not alter it.
std::string designShapeSignature(const Document&);
// Host completion gate of an in-app agent run: the BOM gate first, then the
// audit and the session's verdict on it. callTool reaches the live session.
arkjson::Value designCompletionGate(const std::function<arkjson::Value(const std::string&,const arkjson::Value&)>& callTool,bool imageInput);
}
