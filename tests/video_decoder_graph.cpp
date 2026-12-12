// SPDX-License-Identifier: GPL-3.0-or-later
// Decodes a small H.264 elementary stream through MPCVideoDec, then repeats it
// after a flush and after a seek (flush + NewSegment), which reinitializes the
// H.264 decoder in ResetDecoderState. Every pass must produce the same frames.
#include <windows.h>
#include <dshow.h>
#include <atlbase.h>
#include <memory>
#include <vector>
#include <cstdio>
#include <streams.h>
#include <initguid.h>
#include <moreuuids.h>
#include <dvdmedia.h>
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"strmiids.lib")
#pragma comment(lib,"winmm.lib")
#pragma comment(lib,"uuid.lib")
HINSTANCE g_hInst = GetModuleHandleW(nullptr);
#define CHECK(x) do { HRESULT result=(x); if(FAILED(result)){printf("FAIL %d: %s = %08lx\n",__LINE__,#x,result);return 1;} }while(0)
#define REQUIRE(x) do { if(!(x)){printf("FAIL %d: %s\n",__LINE__,#x);return 1;} }while(0)

class SourcePin final : public CBaseOutputPin {
	CMediaType m_type;
public:
	SourcePin(CBaseFilter* filter, CCritSec* lock, HRESULT* hr, const CMediaType& type)
		: CBaseOutputPin(NAME("Test source pin"),filter,lock,hr,L"Out"),m_type(type) {}
	HRESULT CheckMediaType(const CMediaType*) override { return S_OK; }
	HRESULT GetMediaType(int index, CMediaType* type) override {
		if(index) return VFW_S_NO_MORE_ITEMS; *type=m_type; return S_OK;
	}
	HRESULT DecideBufferSize(IMemAllocator* allocator, ALLOCATOR_PROPERTIES* props) override {
		props->cBuffers=4; props->cbBuffer=65536; props->cbAlign=1; props->cbPrefix=0;
		ALLOCATOR_PROPERTIES actual{}; return allocator->SetProperties(props,&actual);
	}
	HRESULT Send(const std::vector<BYTE>& bytes) {
		CComPtr<IMediaSample> sample;
		HRESULT hr=GetDeliveryBuffer(&sample,nullptr,nullptr,0); if(FAILED(hr))return hr;
		BYTE* data=nullptr; if(FAILED(hr=sample->GetPointer(&data)))return hr;
		if(bytes.size()>static_cast<size_t>(sample->GetSize()))return E_INVALIDARG;
		memcpy(data,bytes.data(),bytes.size()); sample->SetActualDataLength(static_cast<long>(bytes.size()));
		REFERENCE_TIME start=0,end=400000;
		sample->SetTime(&start,&end); sample->SetSyncPoint(TRUE); sample->SetDiscontinuity(TRUE);
		return Deliver(sample);
	}
};
class Source : public CBaseFilter {
	CCritSec m_lock;
	std::unique_ptr<SourcePin> m_pin;
public:
	Source(HRESULT* hr,const CMediaType& type):CBaseFilter(NAME("Test source"),nullptr,&m_lock,CLSID_NULL) {
		m_pin=std::make_unique<SourcePin>(this,&m_lock,hr,type);
	}
	int GetPinCount() override{return 1;}
	CBasePin* GetPin(int index) override{return index==0?m_pin.get():nullptr;}
	HRESULT Send(const std::vector<BYTE>& data){return m_pin->Send(data);}
};
class Capture : public CBaseRenderer {
public:
	unsigned frames=0;
	Capture(HRESULT* hr):CBaseRenderer(CLSID_VideoRenderer,NAME("Test capture"),nullptr,hr){}
	HRESULT CheckMediaType(const CMediaType* mt) override {return mt->majortype==MEDIATYPE_Video?S_OK:VFW_E_TYPE_NOT_ACCEPTED;}
	HRESULT DoRenderSample(IMediaSample* sample) override {if(sample->GetActualDataLength()>0) ++frames; return S_OK;}
};
static HRESULT LoadFilter(HMODULE module,REFCLSID id,IBaseFilter** result)
{
	using Proc=HRESULT(STDAPICALLTYPE*)(REFCLSID,REFIID,void**);
	auto proc=reinterpret_cast<Proc>(GetProcAddress(module,"DllGetClassObject"));if(!proc)return E_NOINTERFACE;
	CComPtr<IClassFactory> factory;HRESULT hr=proc(id,IID_PPV_ARGS(&factory));
	return FAILED(hr)?hr:factory->CreateInstance(nullptr,IID_PPV_ARGS(result));
}
// Keep the decoder settings of the test run out of the user's registry.
class RegistrySandbox {
	HKEY key=nullptr;
	wchar_t path[160]{};
public:
	bool Open() {
		swprintf_s(path,L"Software\\nanamitm Filters\\Tests\\VideoDecoder-%lu",GetCurrentProcessId());
		return RegCreateKeyExW(HKEY_CURRENT_USER,path,0,nullptr,0,KEY_ALL_ACCESS,nullptr,&key,nullptr)==ERROR_SUCCESS
			&& RegOverridePredefKey(HKEY_CURRENT_USER,key)==ERROR_SUCCESS;
	}
	~RegistrySandbox() {
		if(key) { RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);RegCloseKey(key);RegDeleteTreeW(HKEY_CURRENT_USER,path); }
	}
};
int wmain(int argc,wchar_t** argv)
{
	if(argc<3){printf("usage: video_decoder_graph MPCVideoDec.ax stream.h264\n");return 1;}
	CHECK(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
	RegistrySandbox sandbox;REQUIRE(sandbox.Open());
	HMODULE module=LoadLibraryW(argv[1]);REQUIRE(module);
	std::vector<BYTE> data(65536);
	{
		FILE* f=nullptr;REQUIRE(_wfopen_s(&f,argv[2],L"rb")==0 && f);
		data.resize(fread(data.data(),1,data.size(),f));fclose(f);
		REQUIRE(!data.empty());
	}

	const CLSID id={0xcf5bce2d,0x7d53,0x4d8a,{0xbf,0xf9,0xdd,0x7e,0x57,0x49,0x2d,0xc6}};
	CMediaType input;input.SetType(&MEDIATYPE_Video);input.SetSubtype(&MEDIASUBTYPE_H264);input.SetFormatType(&FORMAT_VideoInfo2);
	VIDEOINFOHEADER2 vih{};vih.AvgTimePerFrame=400000;vih.dwPictAspectRatioX=vih.dwPictAspectRatioY=1;
	auto& bi=vih.bmiHeader;bi.biSize=sizeof(bi);bi.biWidth=bi.biHeight=64;bi.biPlanes=1;bi.biBitCount=24;bi.biCompression=MAKEFOURCC('H','2','6','4');
	input.SetFormat(reinterpret_cast<BYTE*>(&vih),sizeof(vih));

	HRESULT hr=S_OK;
	CComPtr<Source> source=new Source(&hr,input);CHECK(hr);
	CComPtr<Capture> sink=new Capture(&hr);CHECK(hr);
	CComPtr<IBaseFilter> decoder;CHECK(LoadFilter(module,id,&decoder));
	CComPtr<IGraphBuilder> graph;CHECK(graph.CoCreateInstance(CLSID_FilterGraph));
	CHECK(graph->AddFilter(source,L"Source"));CHECK(graph->AddFilter(decoder,L"Decoder"));CHECK(graph->AddFilter(sink,L"Capture"));
	CComPtr<IEnumPins> pins;CHECK(decoder->EnumPins(&pins));
	CComPtr<IPin> in,out;CHECK(pins->Next(1,&in,nullptr));CHECK(pins->Next(1,&out,nullptr));
	CHECK(graph->ConnectDirect(source->GetPin(0),in,&input));
	CHECK(graph->ConnectDirect(out,sink->GetPin(0),nullptr));
	CComQIPtr<IMediaFilter> media(graph);CHECK(media->SetSyncSource(nullptr));
	CComQIPtr<IMediaControl> control(graph);CHECK(control->Run());

	// 0: initial play, 1: flush only, 2: seek (flush + NewSegment reinitializes H.264).
	unsigned expected=0;
	for(int pass=0;pass<3;pass++){
		if(pass){CHECK(in->BeginFlush());CHECK(in->EndFlush());}
		if(pass!=1)CHECK(in->NewSegment(0,10000000,1.0));
		const unsigned before=sink->frames;
		CHECK(source->Send(data));
		CHECK(in->EndOfStream());
		const unsigned frames=sink->frames-before;
		printf("pass %d: %u frames\n",pass,frames);
		if(!pass)expected=frames;
		REQUIRE(frames>0 && frames==expected);
	}
	CHECK(control->Stop());
	printf("PASS H.264 decode, flush and seek reinitialization (%u frames per pass)\n",expected);
	return 0;
}
