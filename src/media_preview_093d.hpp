#pragma once
#include "ark/io.hpp"
#include "ark/model.hpp"
#include <string>
namespace ark {
// 093D: what an agent sees of an image or clip: the picture reduced to at most
// 1024 px, or six instants of a GIF/video. path names a file on disk when the
// asset is not part of the document. Display only; the source is not modified.
Image mediaPreview093D(const ImageAsset&,const std::string& path={},const std::string& documentDirectory={});
}
