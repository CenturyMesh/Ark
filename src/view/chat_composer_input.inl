// #72 composer input: paste (Ctrl+V, Shift+Insert, the EDIT's Paste) and drops
// of images as conversation context. Clipboard bitmaps are scaled and encoded
// locally within assistantPastedImageBytes; nothing is sent until Send/Queue.
// A text clipboard keeps the ordinary text paste.
namespace chat_paste {
template<class T>struct Com {T* p=nullptr;~Com(){if(p)p->Release();}T** out(){return &p;}T* operator->()const{return p;}};
struct Apartment {HRESULT code=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);~Apartment(){if(SUCCEEDED(code))CoUninitialize();}};
static void need(HRESULT result,const char* what){if(FAILED(result))throw std::runtime_error(what);}
static std::vector<unsigned char> encode(IWICImagingFactory* factory,IWICBitmapSource* source,bool jpeg){
    Com<IStream> stream;need(CreateStreamOnHGlobal(nullptr,TRUE,stream.out()),"Could not encode the pasted image.");
    Com<IWICBitmapEncoder> encoder;need(factory->CreateEncoder(jpeg?GUID_ContainerFormatJpeg:GUID_ContainerFormatPng,nullptr,encoder.out()),"Could not encode the pasted image.");
    need(encoder->Initialize(stream.p,WICBitmapEncoderNoCache),"Could not encode the pasted image.");
    Com<IWICBitmapFrameEncode> frame;Com<IPropertyBag2> options;need(encoder->CreateNewFrame(frame.out(),options.out()),"Could not encode the pasted image.");
    if(jpeg&&options.p){PROPBAG2 option{};option.pstrName=const_cast<LPOLESTR>(L"ImageQuality");VARIANT value;VariantInit(&value);value.vt=VT_R4;value.fltVal=.88f;options->Write(1,&option,&value);}
    need(frame->Initialize(options.p),"Could not encode the pasted image.");
    UINT width=0,height=0;need(source->GetSize(&width,&height),"Could not read the pasted image size.");need(frame->SetSize(width,height),"Could not encode the pasted image.");
    WICPixelFormatGUID format=jpeg?GUID_WICPixelFormat24bppBGR:GUID_WICPixelFormat32bppBGRA;need(frame->SetPixelFormat(&format),"Could not encode the pasted image.");
    Com<IWICFormatConverter> converter;need(factory->CreateFormatConverter(converter.out()),"Could not convert the pasted image.");
    need(converter->Initialize(source,format,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom),"Could not convert the pasted image.");
    need(frame->WriteSource(converter.p,nullptr),"Could not encode the pasted image.");need(frame->Commit(),"Could not encode the pasted image.");need(encoder->Commit(),"Could not encode the pasted image.");
    STATSTG stat{};need(stream->Stat(&stat,STATFLAG_NONAME),"Could not encode the pasted image.");if(stat.cbSize.QuadPart>64ull*1024*1024)throw std::runtime_error("The pasted image is too large to encode.");
    LARGE_INTEGER zero{};need(stream->Seek(zero,STREAM_SEEK_SET,nullptr),"Could not encode the pasted image.");
    std::vector<unsigned char> bytes((size_t)stat.cbSize.QuadPart);ULONG read=0;need(stream->Read(bytes.data(),(ULONG)bytes.size(),&read),"Could not encode the pasted image.");if(read!=bytes.size())throw std::runtime_error("Could not encode the pasted image.");return bytes;
}
// Long side at most assistantPastedImageSide; PNG when it fits the byte bound,
// else JPEG; then three quarters smaller until one fits.
static std::vector<unsigned char> normalize(IWICImagingFactory* factory,IWICBitmapSource* source){
    UINT width=0,height=0;need(source->GetSize(&width,&height),"Could not read the pasted image size.");
    if(!width||!height||width>32768||height>32768||(std::uint64_t)width*height>256ull*1024*1024)throw std::runtime_error("The pasted image must be at most 32768 pixels per side.");
    double scale=std::min(1.,(double)assistantPastedImageSide/std::max(width,height));
    for(int attempt=0;attempt<8;++attempt){
        const UINT w=std::max(1u,(UINT)std::lround(width*scale)),h=std::max(1u,(UINT)std::lround(height*scale));
        Com<IWICBitmapScaler> scaler;IWICBitmapSource* sized=source;
        if(w!=width||h!=height){need(factory->CreateBitmapScaler(scaler.out()),"Could not scale the pasted image.");need(scaler->Initialize(source,w,h,WICBitmapInterpolationModeFant),"Could not scale the pasted image.");sized=scaler.p;}
        auto png=encode(factory,sized,false);if(png.size()<=assistantPastedImageBytes)return png;
        auto jpeg=encode(factory,sized,true);if(jpeg.size()<=assistantPastedImageBytes)return jpeg;
        scale*=.75;
    }
    throw std::runtime_error("The pasted image could not be reduced to the paste size bound.");
}
static IWICImagingFactory* factory(Com<IWICImagingFactory>& owner){need(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(owner.out())),"Windows Imaging Component is unavailable.");return owner.p;}
static std::vector<unsigned char> normalizeEncoded(const std::vector<unsigned char>& bytes){
    Apartment apartment;Com<IWICImagingFactory> owner;auto* wic=factory(owner);Com<IWICStream> stream;need(wic->CreateStream(stream.out()),"Could not read the image.");
    need(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()),(DWORD)bytes.size()),"Could not read the image.");
    Com<IWICBitmapDecoder> decoder;need(wic->CreateDecoderFromStream(stream.p,nullptr,WICDecodeMetadataCacheOnLoad,decoder.out()),"This image format cannot be read; paste a PNG, JPEG, BMP, GIF or TIFF image.");
    Com<IWICBitmapFrameDecode> frame;need(decoder->GetFrame(0,frame.out()),"Could not read the image.");return normalize(wic,frame.p);
}
static bool pngHeader(const std::vector<unsigned char>& bytes,unsigned& width,unsigned& height){
    if(bytes.size()<24||bytes[0]!=137||bytes[1]!='P'||bytes[2]!='N'||bytes[3]!='G')return false;
    width=(unsigned)bytes[16]<<24|(unsigned)bytes[17]<<16|(unsigned)bytes[18]<<8|bytes[19];height=(unsigned)bytes[20]<<24|(unsigned)bytes[21]<<16|(unsigned)bytes[22]<<8|bytes[23];return true;
}
static bool imageExtension(const std::filesystem::path& path){auto extension=path.extension().wstring();for(auto& c:extension)c=(wchar_t)towlower(c);return extension==L".png"||extension==L".jpg"||extension==L".jpeg"||extension==L".bmp"||extension==L".gif"||extension==L".tif"||extension==L".tiff"||extension==L".webp";}
static unsigned g_pasteSerial=0;
}
// The connector (or team role) that would refuse images, or empty when all accept them.
static std::string assistantImageRouteRefusal(){
    auto name=[](const AssistantConfig& config){return config.authMode==AssistantAuthMode::CliAccount?(config.provider=="claude-code"?std::string("Claude Code"):std::string("Grok Build")):config.provider=="ollama"?"Local model "+config.model:config.provider+(config.model.empty()?std::string():" / "+config.model);};
    if(!g_teamMode)return g_assistantConfig.imageInputSupported?std::string():name(g_assistantConfig);
    for(unsigned i=0;i<teamActiveRoleCount();++i){const auto config=teamRoleConfig(teamRoleSlot(i));if(!config.imageInputSupported)return std::string(g_teamRoleLabels[teamRoleSlot(i)])+" ("+name(config)+")";}
    return {};
}
// Never silently: images are not reduced to text or dropped on the way out.
static void requireAssistantImageRoute(){
    if(g_pendingAssistantImages.empty())return;const auto refusal=assistantImageRouteRefusal();
    if(!refusal.empty())throw std::runtime_error(refusal+" does not take images. Remove the images or choose an image-capable connector (OpenAI, Claude, Claude Code or a vision model). Nothing was sent.");
}
static std::size_t pendingAssistantImageBytes(){std::size_t bytes=0;for(const auto& image:g_pendingAssistantImages)bytes+=image.base64.size();return bytes;}
// Adds pasted or dropped images. A first image in an empty composer selects Discuss.
static void addDiscussionImages(std::vector<AssistantImageAttachment>& batch,const char* verb){
    if(batch.empty())return;checkPendingAssistantImageContext();
    if(batch.size()>assistantReferenceLimit-g_pendingAssistantImages.size())throw std::runtime_error("A message takes at most "+std::to_string(assistantReferenceLimit)+" images; remove one first.");
    std::size_t bytes=pendingAssistantImageBytes();for(const auto& image:batch)bytes+=image.base64.size();
    if(bytes>assistantMessageImageBytes)throw std::runtime_error("These images would take "+std::to_string((bytes+524288)/1048576)+" MiB of the "+std::to_string(assistantMessageImageBytes/1048576)+" MiB a message can carry. Send or remove some images first.");
    const bool fresh=g_pendingAssistantImages.empty();appendAssistantImages(batch);if(fresh)g_assistantImageMode=AssistantImageMode::Discuss;
    const auto refusal=assistantImageRouteRefusal();
    g_error=!refusal.empty();g_status=refusal.empty()?std::string(verb)+" for discussion. Write your message, then Send; the image stays local until then.":refusal+" does not take images: Send will refuse until you remove them or switch connector.";
    if(g_chatInput)SetFocus(g_chatInput);
}
// One image file as an attachment: kept byte for byte when it is a PNG/JPEG
// within the paste bounds, otherwise decoded and normalized like a bitmap.
static AssistantImageAttachment discussionImageFromFile(const std::filesystem::path& path,const std::string& name){
    std::error_code error;const auto size=std::filesystem::file_size(path,error);if(error||!size||size>64ull*1024*1024)throw std::runtime_error("Choose a readable image file of at most 64 MiB.");
    std::ifstream in(path,std::ios::binary);std::vector<unsigned char> bytes((size_t)size);if(!in.read(reinterpret_cast<char*>(bytes.data()),(std::streamsize)bytes.size()))throw std::runtime_error("The image file could not be read completely.");
    const bool jpeg=bytes.size()>=4&&bytes[0]==0xFF&&bytes[1]==0xD8;unsigned width=0,height=0;
    const bool keep=bytes.size()<=assistantPastedImageBytes&&((chat_paste::pngHeader(bytes,width,height)&&std::max(width,height)<=assistantPastedImageSide)||(jpeg&&bytes.size()<=assistantPastedImageBytes/2));
    auto stem=std::filesystem::u8path(name).stem().u8string();std::string base(stem.begin(),stem.end());if(base.empty())base="Image";
    if(keep){try{return assistantImageAttachment(bytes,name);}catch(const std::exception&){}}
    const auto normalized=chat_paste::normalizeEncoded(bytes);return assistantImageAttachment(normalized,base+(normalized[0]==137?".png":".jpg"));
}
static void addDiscussionImageFiles(const std::vector<std::string>& paths,const char* verb){
    std::vector<AssistantImageAttachment> batch;
    for(const auto& path:paths){const auto file=std::filesystem::u8path(path);const auto name=file.filename().u8string();
        try{batch.push_back(discussionImageFromFile(file,std::string(name.begin(),name.end())));}
        catch(const std::exception& error){throw std::runtime_error(std::string(name.begin(),name.end())+": "+error.what());}}
    addDiscussionImages(batch,verb);
}
// What a paste offers: text keeps the ordinary paste; otherwise image files,
// or one image as encoded bytes (a PNG, or the bitmap as a BMP file).
struct ClipboardImages {bool text=false;std::vector<std::string> files;std::vector<unsigned char> encoded;};
static std::optional<ClipboardImages> g_clipboardTestImages; // self-test seam: no system clipboard needed
// CF_DIB / CF_DIBV5 bytes as a BMP file, so WIC decodes them (colour masks and palettes included).
static std::vector<unsigned char> clipboardDibAsBmp(const unsigned char* dib,size_t size){
    if(size<sizeof(BITMAPINFOHEADER))throw std::runtime_error("The clipboard bitmap is incomplete.");
    BITMAPINFOHEADER header{};std::memcpy(&header,dib,sizeof header);if(header.biSize<sizeof header||header.biSize>size)throw std::runtime_error("The clipboard bitmap is incomplete.");
    size_t offset=header.biSize;if(header.biCompression==BI_BITFIELDS&&header.biSize==sizeof(BITMAPINFOHEADER))offset+=12;
    offset+=(size_t)(header.biClrUsed?header.biClrUsed:(header.biBitCount<=8?1u<<header.biBitCount:0))*4;if(offset>size)throw std::runtime_error("The clipboard bitmap is incomplete.");
    BITMAPFILEHEADER file{};file.bfType=0x4D42;file.bfSize=(DWORD)(sizeof file+size);file.bfOffBits=(DWORD)(sizeof file+offset);
    std::vector<unsigned char> out(sizeof file+size);std::memcpy(out.data(),&file,sizeof file);std::memcpy(out.data()+sizeof file,dib,size);return out;
}
static ClipboardImages readClipboardImages(){
    if(g_clipboardTestImages)return *g_clipboardTestImages;
    ClipboardImages clip;const UINT pngFormat=RegisterClipboardFormatW(L"PNG");
    if(IsClipboardFormatAvailable(CF_UNICODETEXT)||IsClipboardFormatAvailable(CF_TEXT)){clip.text=true;return clip;}
    const bool files=IsClipboardFormatAvailable(CF_HDROP)!=FALSE,png=pngFormat&&IsClipboardFormatAvailable(pngFormat),dibV5=IsClipboardFormatAvailable(CF_DIBV5)!=FALSE,dib=IsClipboardFormatAvailable(CF_DIB)!=FALSE;
    if(!files&&!png&&!dib&&!dibV5)return clip;
    struct Clipboard {bool open=false;Clipboard(){for(int i=0;i<10&&!open;++i){open=OpenClipboard(g_window)!=FALSE;if(!open)Sleep(10);}}~Clipboard(){if(open)CloseClipboard();}} clipboard;
    if(!clipboard.open)throw std::runtime_error("The clipboard is busy; paste again.");
    auto bytes=[](HANDLE handle,std::vector<unsigned char>& out){if(!handle)return false;const SIZE_T size=GlobalSize(handle);if(!size||size>64u*1024*1024)return false;const void* data=GlobalLock(handle);if(!data)return false;out.assign((const unsigned char*)data,(const unsigned char*)data+size);GlobalUnlock(handle);return true;};
    if(files){if(HDROP drop=(HDROP)GetClipboardData(CF_HDROP)){const UINT count=DragQueryFileW(drop,0xffffffff,nullptr,0);for(UINT i=0;i<count&&i<64;++i){const UINT length=DragQueryFileW(drop,i,nullptr,0);std::vector<wchar_t> name((size_t)length+1);DragQueryFileW(drop,i,name.data(),length+1);const std::filesystem::path path(name.data());if(!chat_paste::imageExtension(path))continue;const auto utf8=path.u8string();clip.files.emplace_back(utf8.begin(),utf8.end());}}return clip;}
    if(png&&bytes(GetClipboardData(pngFormat),clip.encoded))return clip;
    std::vector<unsigned char> raw;if((dibV5&&bytes(GetClipboardData(CF_DIBV5),raw))||(dib&&bytes(GetClipboardData(CF_DIB),raw)))clip.encoded=clipboardDibAsBmp(raw.data(),raw.size());
    return clip;
}
// True when the clipboard held images (now attached); false leaves the
// ordinary text paste to the EDIT control.
static bool pasteAssistantClipboardImages(){
    const auto clip=readClipboardImages();if(clip.text)return false;
    if(!clip.files.empty()){addDiscussionImageFiles(clip.files,clip.files.size()==1?"Image file pasted":"Image files pasted");return true;}
    if(clip.encoded.empty())return false;
    const auto encoded=chat_paste::normalizeEncoded(clip.encoded);
    std::vector<AssistantImageAttachment> batch;batch.push_back(assistantImageAttachment(encoded,"Pasted image "+std::to_string(++chat_paste::g_pasteSerial)+(encoded[0]==137?".png":".jpg")));
    addDiscussionImages(batch,"Image pasted");return true;
}
static LRESULT CALLBACK chatComposerProc(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(message==WM_PASTE){try{if(pasteAssistantClipboardImages()){layout();InvalidateRect(g_window,nullptr,FALSE);g_studioFrameRequested=true;return 0;}}catch(const std::exception& error){g_error=true;g_status=error.what();g_studioFrameRequested=true;return 0;}}
    return DefSubclassProc(window,message,wp,lp);
}
static void installChatComposerInput(){if(g_chatInput)SetWindowSubclass(g_chatInput,chatComposerProc,72,0);}
// Main loop: Ctrl+V / Shift+Insert in the composer reach the same paste.
static bool chatComposerPasteKey(const MSG& msg){
    if(msg.hwnd!=g_chatInput||msg.message!=WM_KEYDOWN)return false;
    const bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0,shift=(GetKeyState(VK_SHIFT)&0x8000)!=0,alt=(GetKeyState(VK_MENU)&0x8000)!=0;
    if(alt||!((ctrl&&!shift&&msg.wParam=='V')||(shift&&!ctrl&&msg.wParam==VK_INSERT)))return false;
    try{if(!pasteAssistantClipboardImages())return false;layout();}catch(const std::exception& error){g_error=true;g_status=error.what();}
    g_studioFrameRequested=true;return true;
}
