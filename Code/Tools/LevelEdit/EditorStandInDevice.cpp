// Renegade Level Editor rebuild. Licensed under the GNU GPL v3 with the additional
// terms in LICENSE.md, like the rest of the Command & Conquer Renegade source.


#include "stdafx.h"
#include "editorstandindevice.h"
#include "dx8wrapper.h"
#include <d3d8.h>
#include <map>
#include <set>
#include <vector>


namespace {

class StandInDeviceClass;
StandInDeviceClass *	TheDevice		= NULL;
const DWORD		RETRY_TIME		= 2000;


bool
Is_Block_Format (D3DFORMAT format)
{
	return format == D3DFMT_DXT1 || format == D3DFMT_DXT2 || format == D3DFMT_DXT3 ||
		format == D3DFMT_DXT4 || format == D3DFMT_DXT5;
}


UINT
Unit_Bytes (D3DFORMAT format)
{
	switch (format)
	{
		case D3DFMT_DXT1:
			return 8;
		case D3DFMT_DXT2:
		case D3DFMT_DXT3:
		case D3DFMT_DXT4:
		case D3DFMT_DXT5:
			return 16;
		case D3DFMT_R8G8B8:
			return 3;
		case D3DFMT_R3G3B2:
		case D3DFMT_A8:
		case D3DFMT_P8:
		case D3DFMT_L8:
		case D3DFMT_A4L4:
			return 1;
		case D3DFMT_R5G6B5:
		case D3DFMT_X1R5G5B5:
		case D3DFMT_A1R5G5B5:
		case D3DFMT_A4R4G4B4:
		case D3DFMT_A8R3G3B2:
		case D3DFMT_X4R4G4B4:
		case D3DFMT_A8P8:
		case D3DFMT_A8L8:
		case D3DFMT_V8U8:
		case D3DFMT_L6V5U5:
		case D3DFMT_UYVY:
		case D3DFMT_YUY2:
		case D3DFMT_D16_LOCKABLE:
		case D3DFMT_D15S1:
		case D3DFMT_D16:
			return 2;
		default:
			return 4;
	}
}


UINT
Row_Bytes (D3DFORMAT format, UINT width)
{
	return Is_Block_Format (format) ? ((width + 3) / 4) * Unit_Bytes (format) : width * Unit_Bytes (format);
}


UINT
Row_Count (D3DFORMAT format, UINT height)
{
	return Is_Block_Format (format) ? (height + 3) / 4 : height;
}


UINT
Pitch_Bytes (D3DFORMAT format, UINT width)
{
	return (Row_Bytes (format, width) + 3) & ~3u;
}


class StandInResourceClass
{
public:
	virtual ~StandInResourceClass (void) { }
	virtual bool		Make_Real (IDirect3DDevice8 *real) = 0;
	virtual void		Drop_Real (void) = 0;
	virtual void		Drop_Shadow (void) = 0;
};


void		Register (StandInResourceClass *resource, bool add);
void		Hold_Device (bool hold);
HRESULT	Return_Device (IDirect3DDevice8 **device);
void		Count_Lock (int change);


class StandInSurfaceClass : public IDirect3DSurface8, public StandInResourceClass
{
public:

	enum KIND { IMAGE, TARGET, DEPTH, LEVEL, DEVICE_OWNED };

	StandInSurfaceClass (KIND kind, UINT width, UINT height, D3DFORMAT format, D3DPOOL pool, DWORD usage, IUnknown *container) :
		Real (NULL), Refs (1), Kind (kind), Container (container), Lockable (FALSE)
	{
		::ZeroMemory (&Desc, sizeof (Desc));
		Desc.Format = format;
		Desc.Type = D3DRTYPE_SURFACE;
		Desc.Usage = usage;
		Desc.Pool = pool;
		Desc.Width = width;
		Desc.Height = height;
		Desc.Size = Pitch_Bytes (format, width) * Row_Count (format, height);
		if (Kind != LEVEL && Kind != DEVICE_OWNED) {
			Register (this, true);
			Hold_Device (true);
		}
	}

	virtual ~StandInSurfaceClass (void)
	{
		Drop_Real ();
		if (Kind != LEVEL && Kind != DEVICE_OWNED) {
			Register (this, false);
		}
	}

	BYTE *Get_Bits (void)
	{
		if (Bits.empty ()) {
			Bits.resize (Desc.Size + 16);
		}
		return &Bits[0];
	}

	bool Has_Bits (void) const { return !Bits.empty (); }

	bool Fill (IDirect3DSurface8 *target)
	{
		D3DLOCKED_RECT locked;
		if (FAILED (target->LockRect (&locked, NULL, 0))) {
			return false;
		}
		UINT bytes = Row_Bytes (Desc.Format, Desc.Width);
		UINT pitch = Pitch_Bytes (Desc.Format, Desc.Width);
		UINT rows = Row_Count (Desc.Format, Desc.Height);
		for (UINT row = 0; row < rows; row ++) {
			::memcpy ((BYTE *)locked.pBits + (int)row * locked.Pitch, &Bits[row * pitch], bytes);
		}
		target->UnlockRect ();
		return true;
	}

	virtual bool Make_Real (IDirect3DDevice8 *real)
	{
		HRESULT hr = E_FAIL;
		if (Kind == IMAGE) {
			hr = real->CreateImageSurface (Desc.Width, Desc.Height, Desc.Format, &Real);
		} else if (Kind == TARGET) {
			hr = real->CreateRenderTarget (Desc.Width, Desc.Height, Desc.Format, Desc.MultiSampleType, Lockable, &Real);
		} else if (Kind == DEPTH) {
			hr = real->CreateDepthStencilSurface (Desc.Width, Desc.Height, Desc.Format, Desc.MultiSampleType, &Real);
		}
		if (FAILED (hr) || Real == NULL) {
			Real = NULL;
			return false;
		}
		return Kind != IMAGE || !Has_Bits () || Fill (Real);
	}

	virtual void Drop_Real (void)
	{
		if (Real != NULL) {
			Real->Release ();
			Real = NULL;
		}
	}

	virtual void Drop_Shadow (void) { std::vector<BYTE> ().swap (Bits); }

	STDMETHOD (QueryInterface) (REFIID riid, void **object)
	{
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == __uuidof (IUnknown) || riid == Surface_IID ()) {
			*object = static_cast<IDirect3DSurface8 *> (this);
			AddRef ();
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}

	STDMETHOD_ (ULONG, AddRef) (void)
	{
		return (Kind == LEVEL) ? Container->AddRef () : ::InterlockedIncrement (&Refs);
	}

	STDMETHOD_ (ULONG, Release) (void)
	{
		if (Kind == LEVEL) {
			return Container->Release ();
		}
		LONG refs = ::InterlockedDecrement (&Refs);
		if (refs == 0) {
			bool holds = (Kind != DEVICE_OWNED);
			delete this;
			if (holds) {
				Hold_Device (false);
			}
		}
		return refs;
	}

	STDMETHOD (GetDevice) (IDirect3DDevice8 **device) { return Return_Device (device); }
	STDMETHOD (SetPrivateData) (REFGUID, const void *, DWORD, DWORD) { return D3D_OK; }
	STDMETHOD (GetPrivateData) (REFGUID, void *, DWORD *) { return D3DERR_NOTFOUND; }
	STDMETHOD (FreePrivateData) (REFGUID) { return D3DERR_NOTFOUND; }

	STDMETHOD (GetContainer) (REFIID riid, void **container)
	{
		if (Container != NULL) {
			return Container->QueryInterface (riid, container);
		}
		IDirect3DDevice8 *device = NULL;
		HRESULT hr = Return_Device (&device);
		if (SUCCEEDED (hr)) {
			hr = device->QueryInterface (riid, container);
			device->Release ();
		}
		return hr;
	}

	STDMETHOD (GetDesc) (D3DSURFACE_DESC *desc)
	{
		*desc = Desc;
		return D3D_OK;
	}

	STDMETHOD (LockRect) (D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
	{
		if (Real != NULL) {
			return Real->LockRect (locked, rect, flags);
		}
		UINT pitch = Pitch_Bytes (Desc.Format, Desc.Width);
		BYTE *bits = Get_Bits ();
		if (rect != NULL) {
			if (Is_Block_Format (Desc.Format)) {
				bits += (rect->top / 4) * pitch + (rect->left / 4) * Unit_Bytes (Desc.Format);
			} else {
				bits += rect->top * pitch + rect->left * Unit_Bytes (Desc.Format);
			}
		}
		locked->Pitch = pitch;
		locked->pBits = bits;
		Count_Lock (1);
		return D3D_OK;
	}

	STDMETHOD (UnlockRect) (void)
	{
		if (Real != NULL) {
			return Real->UnlockRect ();
		}
		Count_Lock (-1);
		return D3D_OK;
	}

	static const IID &Surface_IID (void)
	{
		static const IID iid = { 0xb96eebca, 0xb326, 0x4ea5, { 0x88, 0x2f, 0x2f, 0xf5, 0xba, 0xe0, 0x21, 0xdd } };
		return iid;
	}

	IDirect3DSurface8 *	Real;
	LONG						Refs;
	KIND						Kind;
	IUnknown *				Container;
	BOOL						Lockable;
	D3DSURFACE_DESC		Desc;
	std::vector<BYTE>		Bits;
};


class StandInTextureClass : public IDirect3DTexture8, public StandInResourceClass
{
public:

	StandInTextureClass (UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool) :
		Real (NULL), Refs (1), Usage (usage), Pool (pool), Lod (0), Priority (0)
	{
		UINT full = 1;
		for (UINT size = max (width, height); size > 1; size >>= 1) {
			full ++;
		}
		if (levels == 0 || levels > full) {
			levels = full;
		}
		for (UINT index = 0; index < levels; index ++) {
			StandInSurfaceClass *level = new StandInSurfaceClass (StandInSurfaceClass::LEVEL, max (width >> index, 1u), max (height >> index, 1u),
				format, pool, usage, static_cast<IDirect3DTexture8 *> (this));
			Levels.push_back (level);
		}
		Register (this, true);
		Hold_Device (true);
	}

	virtual ~StandInTextureClass (void)
	{
		Register (this, false);
		for (size_t index = 0; index < Levels.size (); index ++) {
			delete Levels[index];
		}
		if (Real != NULL) {
			Real->Release ();
		}
	}

	virtual bool Make_Real (IDirect3DDevice8 *real)
	{
		const D3DSURFACE_DESC &desc = Levels[0]->Desc;
		if (FAILED (real->CreateTexture (desc.Width, desc.Height, (UINT)Levels.size (), Usage, desc.Format, Pool, &Real)) || Real == NULL) {
			Real = NULL;
			return false;
		}

		bool any_bits = false;
		for (size_t index = 0; index < Levels.size (); index ++) {
			any_bits |= Levels[index]->Has_Bits ();
		}
		bool target = (Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) != 0;
		IDirect3DTexture8 *source = Real;
		if (any_bits && Pool == D3DPOOL_DEFAULT && !target) {
			source = NULL;
			if (FAILED (real->CreateTexture (desc.Width, desc.Height, (UINT)Levels.size (), 0, desc.Format, D3DPOOL_SYSTEMMEM, &source))) {
				return false;
			}
		}

		bool ok = true;
		for (UINT index = 0; index < Levels.size () && ok; index ++) {
			IDirect3DSurface8 *level = NULL;
			ok = SUCCEEDED (Real->GetSurfaceLevel (index, &level));
			Levels[index]->Real = level;
			if (ok && !target && Levels[index]->Has_Bits ()) {
				IDirect3DSurface8 *to = NULL;
				ok = SUCCEEDED (source->GetSurfaceLevel (index, &to)) && Levels[index]->Fill (to);
				if (to != NULL) {
					to->Release ();
				}
			}
		}
		if (source != Real) {
			ok = ok && SUCCEEDED (real->UpdateTexture (source, Real));
			source->Release ();
		}
		if (ok) {
			Real->SetPriority (Priority);
			Real->SetLOD (Lod);
		}
		return ok;
	}

	virtual void Drop_Real (void)
	{
		for (size_t index = 0; index < Levels.size (); index ++) {
			Levels[index]->Drop_Real ();
		}
		if (Real != NULL) {
			Real->Release ();
			Real = NULL;
		}
	}

	virtual void Drop_Shadow (void)
	{
		for (size_t index = 0; index < Levels.size (); index ++) {
			Levels[index]->Drop_Shadow ();
		}
	}

	STDMETHOD (QueryInterface) (REFIID riid, void **object)
	{
		static const IID texture = { 0xe4cdd575, 0x2866, 0x4f01, { 0xb1, 0x2e, 0x7e, 0xec, 0xe1, 0xec, 0x93, 0x58 } };
		static const IID base = { 0xb4211cfa, 0x51b9, 0x4a9f, { 0xab, 0x78, 0xdb, 0x99, 0xb2, 0xbb, 0x67, 0x8e } };
		static const IID resource = { 0x1b36bb7b, 0x09b7, 0x410a, { 0xb4, 0x45, 0x7d, 0x14, 0x30, 0xd7, 0xb3, 0x3f } };
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == __uuidof (IUnknown) || riid == texture || riid == base || riid == resource) {
			*object = static_cast<IDirect3DTexture8 *> (this);
			AddRef ();
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}

	STDMETHOD_ (ULONG, AddRef) (void) { return ::InterlockedIncrement (&Refs); }
	STDMETHOD_ (ULONG, Release) (void)
	{
		LONG refs = ::InterlockedDecrement (&Refs);
		if (refs == 0) {
			delete this;
			Hold_Device (false);
		}
		return refs;
	}

	STDMETHOD (GetDevice) (IDirect3DDevice8 **device) { return Return_Device (device); }
	STDMETHOD (SetPrivateData) (REFGUID, const void *, DWORD, DWORD) { return D3D_OK; }
	STDMETHOD (GetPrivateData) (REFGUID, void *, DWORD *) { return D3DERR_NOTFOUND; }
	STDMETHOD (FreePrivateData) (REFGUID) { return D3DERR_NOTFOUND; }
	STDMETHOD_ (DWORD, SetPriority) (DWORD priority)
	{
		DWORD old = Priority;
		Priority = priority;
		return (Real != NULL) ? Real->SetPriority (priority) : old;
	}
	STDMETHOD_ (DWORD, GetPriority) (void) { return Priority; }
	STDMETHOD_ (void, PreLoad) (void)
	{
		if (Real != NULL) {
			Real->PreLoad ();
		}
	}
	STDMETHOD_ (D3DRESOURCETYPE, GetType) (void) { return D3DRTYPE_TEXTURE; }
	STDMETHOD_ (DWORD, SetLOD) (DWORD lod)
	{
		DWORD old = Lod;
		Lod = lod;
		return (Real != NULL) ? Real->SetLOD (lod) : old;
	}
	STDMETHOD_ (DWORD, GetLOD) (void) { return Lod; }
	STDMETHOD_ (DWORD, GetLevelCount) (void) { return (DWORD)Levels.size (); }

	STDMETHOD (GetLevelDesc) (UINT level, D3DSURFACE_DESC *desc)
	{
		return (level < Levels.size ()) ? Levels[level]->GetDesc (desc) : D3DERR_INVALIDCALL;
	}
	STDMETHOD (GetSurfaceLevel) (UINT level, IDirect3DSurface8 **surface)
	{
		if (level >= Levels.size ()) {
			*surface = NULL;
			return D3DERR_INVALIDCALL;
		}
		*surface = Levels[level];
		AddRef ();
		return D3D_OK;
	}
	STDMETHOD (LockRect) (UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
	{
		if (level >= Levels.size ()) {
			return D3DERR_INVALIDCALL;
		}
		return (Real != NULL) ? Real->LockRect (level, locked, rect, flags) : Levels[level]->LockRect (locked, rect, flags);
	}
	STDMETHOD (UnlockRect) (UINT level)
	{
		if (level >= Levels.size ()) {
			return D3DERR_INVALIDCALL;
		}
		return (Real != NULL) ? Real->UnlockRect (level) : Levels[level]->UnlockRect ();
	}
	STDMETHOD (AddDirtyRect) (const RECT *rect) { return (Real != NULL) ? Real->AddDirtyRect (rect) : D3D_OK; }

	IDirect3DTexture8 *				Real;
	LONG									Refs;
	DWORD									Usage;
	D3DPOOL								Pool;
	DWORD									Lod;
	DWORD									Priority;
	std::vector<StandInSurfaceClass *>	Levels;
};


template<class INTERFACE_TYPE, class DESC_TYPE>
class StandInBufferClass : public INTERFACE_TYPE, public StandInResourceClass
{
public:

	StandInBufferClass (UINT length, DWORD usage, DWORD format, D3DPOOL pool) :
		Real (NULL), Refs (1), Length (length), Usage (usage), Format (format), Pool (pool), Priority (0)
	{
		Bits.resize (length + 16);
		Register (this, true);
		Hold_Device (true);
	}

	virtual ~StandInBufferClass (void)
	{
		Register (this, false);
		Drop_Real ();
	}

	static HRESULT Create (IDirect3DDevice8 *real, UINT length, DWORD usage, DWORD format, D3DPOOL pool, IDirect3DVertexBuffer8 **buffer)
	{
		return real->CreateVertexBuffer (length, usage, format, pool, buffer);
	}
	static HRESULT Create (IDirect3DDevice8 *real, UINT length, DWORD usage, DWORD format, D3DPOOL pool, IDirect3DIndexBuffer8 **buffer)
	{
		return real->CreateIndexBuffer (length, usage, (D3DFORMAT)format, pool, buffer);
	}

	virtual bool Make_Real (IDirect3DDevice8 *real)
	{
		BYTE *data = NULL;
		if (FAILED (Create (real, Length, Usage, Format, Pool, &Real)) || Real == NULL) {
			Real = NULL;
			return false;
		}
		if (FAILED (Real->Lock (0, 0, &data, 0))) {
			return false;
		}
		::memcpy (data, &Bits[0], Length);
		Real->Unlock ();
		return true;
	}

	virtual void Drop_Real (void)
	{
		if (Real != NULL) {
			Real->Release ();
			Real = NULL;
		}
	}

	virtual void Drop_Shadow (void) { std::vector<BYTE> ().swap (Bits); }

	STDMETHOD (QueryInterface) (REFIID riid, void **object)
	{
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == __uuidof (IUnknown)) {
			*object = static_cast<INTERFACE_TYPE *> (this);
			AddRef ();
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}

	STDMETHOD_ (ULONG, AddRef) (void) { return ::InterlockedIncrement (&Refs); }
	STDMETHOD_ (ULONG, Release) (void)
	{
		LONG refs = ::InterlockedDecrement (&Refs);
		if (refs == 0) {
			delete this;
			Hold_Device (false);
		}
		return refs;
	}

	STDMETHOD (GetDevice) (IDirect3DDevice8 **device) { return Return_Device (device); }
	STDMETHOD (SetPrivateData) (REFGUID, const void *, DWORD, DWORD) { return D3D_OK; }
	STDMETHOD (GetPrivateData) (REFGUID, void *, DWORD *) { return D3DERR_NOTFOUND; }
	STDMETHOD (FreePrivateData) (REFGUID) { return D3DERR_NOTFOUND; }
	STDMETHOD_ (DWORD, SetPriority) (DWORD priority)
	{
		DWORD old = Priority;
		Priority = priority;
		return (Real != NULL) ? Real->SetPriority (priority) : old;
	}
	STDMETHOD_ (DWORD, GetPriority) (void) { return Priority; }
	STDMETHOD_ (void, PreLoad) (void)
	{
		if (Real != NULL) {
			Real->PreLoad ();
		}
	}
	STDMETHOD_ (D3DRESOURCETYPE, GetType) (void) { return Type_Of ((INTERFACE_TYPE *)NULL); }

	STDMETHOD (Lock) (UINT offset, UINT size, BYTE **data, DWORD flags)
	{
		if (Real != NULL) {
			return Real->Lock (offset, size, data, flags);
		}
		if (offset > Length) {
			*data = NULL;
			return D3DERR_INVALIDCALL;
		}
		*data = &Bits[offset];
		Count_Lock (1);
		return D3D_OK;
	}

	STDMETHOD (Unlock) (void)
	{
		if (Real != NULL) {
			return Real->Unlock ();
		}
		Count_Lock (-1);
		return D3D_OK;
	}

	STDMETHOD (GetDesc) (DESC_TYPE *desc)
	{
		::ZeroMemory (desc, sizeof (*desc));
		desc->Type = GetType ();
		desc->Usage = Usage;
		desc->Pool = Pool;
		desc->Size = Length;
		Set_Format (desc);
		return D3D_OK;
	}

	static D3DRESOURCETYPE Type_Of (IDirect3DVertexBuffer8 *) { return D3DRTYPE_VERTEXBUFFER; }
	static D3DRESOURCETYPE Type_Of (IDirect3DIndexBuffer8 *) { return D3DRTYPE_INDEXBUFFER; }
	void Set_Format (D3DVERTEXBUFFER_DESC *desc) { desc->Format = D3DFMT_VERTEXDATA; desc->FVF = Format; }
	void Set_Format (D3DINDEXBUFFER_DESC *desc) { desc->Format = (D3DFORMAT)Format; }

	INTERFACE_TYPE *		Real;
	LONG						Refs;
	UINT						Length;
	DWORD						Usage;
	DWORD						Format;
	D3DPOOL					Pool;
	DWORD						Priority;
	std::vector<BYTE>		Bits;
};

typedef StandInBufferClass<IDirect3DVertexBuffer8, D3DVERTEXBUFFER_DESC>	StandInVertexBufferClass;
typedef StandInBufferClass<IDirect3DIndexBuffer8, D3DINDEXBUFFER_DESC>	StandInIndexBufferClass;


HRESULT
Copy_Surface (StandInSurfaceClass *from, const RECT *rects, UINT count, StandInSurfaceClass *to, const POINT *points)
{
	if (from->Desc.Format != to->Desc.Format) {
		return D3DERR_INVALIDCALL;
	}
	if (!from->Has_Bits ()) {
		return D3D_OK;
	}

	D3DFORMAT format = from->Desc.Format;
	UINT unit = Is_Block_Format (format) ? 4 : 1;
	RECT whole = { 0, 0, (LONG)min (from->Desc.Width, to->Desc.Width), (LONG)min (from->Desc.Height, to->Desc.Height) };
	if (rects == NULL || count == 0) {
		rects = &whole;
		count = 1;
		points = NULL;
	}

	UINT from_pitch = Pitch_Bytes (format, from->Desc.Width);
	UINT to_pitch = Pitch_Bytes (format, to->Desc.Width);
	const BYTE *source = from->Get_Bits ();
	BYTE *dest = to->Get_Bits ();
	for (UINT index = 0; index < count; index ++) {
		RECT rect = rects[index];
		POINT at = { rect.left, rect.top };
		if (points != NULL) {
			at = points[index];
		}
		rect.right = min (rect.right, (LONG)from->Desc.Width);
		rect.bottom = min (rect.bottom, (LONG)from->Desc.Height);
		LONG width = min (rect.right - rect.left, (LONG)to->Desc.Width - at.x);
		LONG height = min (rect.bottom - rect.top, (LONG)to->Desc.Height - at.y);
		if (rect.left < 0 || rect.top < 0 || at.x < 0 || at.y < 0 || width <= 0 || height <= 0) {
			continue;
		}
		UINT bytes = Row_Bytes (format, width);
		UINT rows = Row_Count (format, height);
		for (UINT row = 0; row < rows; row ++) {
			::memcpy (dest + (at.y / unit + row) * to_pitch + (at.x / unit) * Unit_Bytes (format),
				source + (rect.top / unit + row) * from_pitch + (rect.left / unit) * Unit_Bytes (format), bytes);
		}
	}
	return D3D_OK;
}


#define PASS_ON(call)				{ return (Real != NULL) ? Real->call : D3D_OK; }
#define PASS_ON_OR(call, other)	{ return (Real != NULL) ? Real->call : (other); }

class StandInDeviceClass : public IDirect3DDevice8
{
public:

	StandInDeviceClass (IDirect3D8 *d3d, UINT adapter, D3DDEVTYPE type, HWND window, DWORD behavior, const D3DPRESENT_PARAMETERS &present) :
		Real (NULL), Refs (1), D3D (d3d), Adapter (adapter), Type (type), Window (window), Behavior (behavior), Present_Info (present),
		Reset_Pending (false), Last_Try (::GetTickCount ()), Locks (0), Thread (::GetCurrentThreadId ()), Vertex_Shader (0), Has_Material (false),
		Has_Viewport (false)
	{
		D3D->AddRef ();
		::InitializeCriticalSection (&Guard);
		Back_Buffer = new StandInSurfaceClass (StandInSurfaceClass::DEVICE_OWNED, present.BackBufferWidth, present.BackBufferHeight,
			present.BackBufferFormat, D3DPOOL_DEFAULT, D3DUSAGE_RENDERTARGET, NULL);
		Depth_Buffer = new StandInSurfaceClass (StandInSurfaceClass::DEVICE_OWNED, present.BackBufferWidth, present.BackBufferHeight,
			present.AutoDepthStencilFormat, D3DPOOL_DEFAULT, D3DUSAGE_DEPTHSTENCIL, NULL);
		Target = Back_Buffer;
		Target_Depth = Depth_Buffer;
		TheDevice = this;
	}

	virtual ~StandInDeviceClass (void)
	{
		TheDevice = NULL;
		delete Back_Buffer;
		delete Depth_Buffer;
		if (Real != NULL) {
			Real->Release ();
		}
		D3D->Release ();
		::DeleteCriticalSection (&Guard);
	}

	bool Take_Screen (bool now)
	{
		if (Real != NULL) {
			return true;
		}
		if (Locks != 0 || ::GetCurrentThreadId () != Thread) {
			return false;
		}
		if (!now && ::GetTickCount () - Last_Try < RETRY_TIME) {
			return false;
		}

		D3DPRESENT_PARAMETERS present = Present_Info;
		D3DDISPLAYMODE mode;
		if (present.Windowed && SUCCEEDED (D3D->GetAdapterDisplayMode (Adapter, &mode))) {
			present.BackBufferFormat = mode.Format;
		}
		IDirect3DDevice8 *real = NULL;
		HRESULT hr = D3D->CreateDevice (Adapter, Type, Window, Behavior, &present, &real);
		Last_Try = ::GetTickCount ();
		if (FAILED (hr) || real == NULL) {
			return false;
		}

		::EnterCriticalSection (&Guard);
		bool ok = true;
		std::set<StandInResourceClass *>::iterator item;
		for (item = Resources.begin (); item != Resources.end () && ok; ++ item) {
			ok = (*item)->Make_Real (real);
		}
		if (!ok) {
			for (item = Resources.begin (); item != Resources.end (); ++ item) {
				(*item)->Drop_Real ();
			}
			::LeaveCriticalSection (&Guard);
			real->Release ();
			return false;
		}
		for (item = Resources.begin (); item != Resources.end (); ++ item) {
			(*item)->Drop_Shadow ();
		}
		::LeaveCriticalSection (&Guard);

		Real = real;
		Present_Info = present;
		Take_Buffers ();
		Restore_States ();
		Reset_Pending = true;
		::OutputDebugString ("Level Editor: the 3D view is available again.\n");
		return true;
	}

	void Take_Buffers (void)
	{
		Real->GetBackBuffer (0, D3DBACKBUFFER_TYPE_MONO, &Back_Buffer->Real);
		Real->GetDepthStencilSurface (&Depth_Buffer->Real);
		if (Back_Buffer->Real != NULL) {
			Back_Buffer->Real->GetDesc (&Back_Buffer->Desc);
		}
		if (Depth_Buffer->Real != NULL) {
			Depth_Buffer->Real->GetDesc (&Depth_Buffer->Desc);
		}
		Back_Buffer->Drop_Shadow ();
		Depth_Buffer->Drop_Shadow ();
	}

	void Restore_States (void)
	{
		for (std::map<DWORD, DWORD>::iterator state = Render_States.begin (); state != Render_States.end (); ++ state) {
			Real->SetRenderState ((D3DRENDERSTATETYPE)state->first, state->second);
		}
		for (std::map<DWORD, DWORD>::iterator state = Stage_States.begin (); state != Stage_States.end (); ++ state) {
			Real->SetTextureStageState (state->first >> 16, (D3DTEXTURESTAGESTATETYPE)(state->first & 0xFFFF), state->second);
		}
		for (std::map<DWORD, D3DMATRIX>::iterator state = Transforms.begin (); state != Transforms.end (); ++ state) {
			Real->SetTransform ((D3DTRANSFORMSTATETYPE)state->first, &state->second);
		}
		for (std::map<DWORD, D3DLIGHT8>::iterator light = Lights.begin (); light != Lights.end (); ++ light) {
			Real->SetLight (light->first, &light->second);
		}
		for (std::map<DWORD, BOOL>::iterator light = Light_Enables.begin (); light != Light_Enables.end (); ++ light) {
			Real->LightEnable (light->first, light->second);
		}
		if (Vertex_Shader != 0) {
			Real->SetVertexShader (Vertex_Shader);
		}
		if (Has_Material) {
			Real->SetMaterial (&Material);
		}
		if (Has_Viewport) {
			Real->SetViewport (&Viewport);
		}
	}

	StandInSurfaceClass *Find_Surface (IDirect3DSurface8 *surface, bool by_real)
	{
		StandInSurfaceClass *found = NULL;
		::EnterCriticalSection (&Guard);
		std::vector<StandInSurfaceClass *> list;
		list.push_back (Back_Buffer);
		list.push_back (Depth_Buffer);
		for (std::set<StandInResourceClass *>::iterator item = Resources.begin (); item != Resources.end () && found == NULL; ++ item) {
			StandInSurfaceClass *own = dynamic_cast<StandInSurfaceClass *> (*item);
			StandInTextureClass *texture = (own == NULL) ? dynamic_cast<StandInTextureClass *> (*item) : NULL;
			if (own != NULL) {
				list.push_back (own);
			} else if (texture != NULL) {
				list.insert (list.end (), texture->Levels.begin (), texture->Levels.end ());
			}
		}
		for (size_t index = 0; index < list.size () && found == NULL; index ++) {
			if ((by_real ? list[index]->Real : static_cast<IDirect3DSurface8 *> (list[index])) == surface) {
				found = list[index];
			}
		}
		::LeaveCriticalSection (&Guard);
		return found;
	}

	IDirect3DSurface8 *Real_Surface (IDirect3DSurface8 *surface)
	{
		if (surface == NULL) {
			return NULL;
		}
		StandInSurfaceClass *own = Find_Surface (surface, false);
		return (own != NULL) ? own->Real : surface;
	}

	HRESULT Give_Surface (HRESULT hr, IDirect3DSurface8 *real, IDirect3DSurface8 **surface)
	{
		*surface = real;
		StandInSurfaceClass *own = (SUCCEEDED (hr) && real != NULL) ? Find_Surface (real, true) : NULL;
		if (own != NULL) {
			real->Release ();
			own->AddRef ();
			*surface = own;
		}
		return hr;
	}

	static IDirect3DBaseTexture8 *Real_Texture (IDirect3DBaseTexture8 *texture)
	{
		if (texture == NULL || texture->GetType () != D3DRTYPE_TEXTURE) {
			return texture;
		}
		return static_cast<StandInTextureClass *> (static_cast<IDirect3DTexture8 *> (texture))->Real;
	}

	template<class OBJECT, class INTERFACE_TYPE>
	HRESULT Give_New (OBJECT *object, INTERFACE_TYPE **result)
	{
		if (Real != NULL && !object->Make_Real (Real)) {
			object->Release ();
			*result = NULL;
			return (Real->TestCooperativeLevel () == D3DERR_DEVICELOST) ? D3DERR_DEVICELOST : D3DERR_OUTOFVIDEOMEMORY;
		}
		if (Real != NULL) {
			object->Drop_Shadow ();
		}
		*result = object;
		return D3D_OK;
	}

	STDMETHOD (QueryInterface) (REFIID riid, void **object)
	{
		static const IID device = { 0x7385e5df, 0x8fe8, 0x41d5, { 0x86, 0xb6, 0xd7, 0xb4, 0x85, 0x47, 0xb6, 0xcf } };
		if (object == NULL) {
			return E_POINTER;
		}
		if (riid == __uuidof (IUnknown) || riid == device) {
			*object = static_cast<IDirect3DDevice8 *> (this);
			AddRef ();
			return S_OK;
		}
		*object = NULL;
		return E_NOINTERFACE;
	}
	STDMETHOD_ (ULONG, AddRef) (void) { return ::InterlockedIncrement (&Refs); }
	STDMETHOD_ (ULONG, Release) (void)
	{
		LONG refs = ::InterlockedDecrement (&Refs);
		if (refs == 0) {
			delete this;
		}
		return refs;
	}

	STDMETHOD (TestCooperativeLevel) (void)
	{
		if (!Take_Screen (false)) {
			return D3DERR_DEVICELOST;
		}
		return Reset_Pending ? D3DERR_DEVICENOTRESET : Real->TestCooperativeLevel ();
	}

	STDMETHOD (Reset) (D3DPRESENT_PARAMETERS *present)
	{
		if (Real == NULL) {
			Present_Info = *present;
			Back_Buffer->Desc.Width = Depth_Buffer->Desc.Width = present->BackBufferWidth;
			Back_Buffer->Desc.Height = Depth_Buffer->Desc.Height = present->BackBufferHeight;
			return D3D_OK;
		}
		bool same = Reset_Pending && present->BackBufferWidth == Present_Info.BackBufferWidth && present->BackBufferHeight == Present_Info.BackBufferHeight;
		if (present->Windowed) {
			present->BackBufferFormat = Present_Info.BackBufferFormat;
		}
		if (same) {
			Reset_Pending = false;
			return D3D_OK;
		}
		Back_Buffer->Drop_Real ();
		Depth_Buffer->Drop_Real ();
		HRESULT hr = Real->Reset (present);
		if (SUCCEEDED (hr)) {
			Reset_Pending = false;
			Present_Info = *present;
			Take_Buffers ();
		}
		return hr;
	}

	STDMETHOD (Present) (const RECT *source, const RECT *dest, HWND window, const RGNDATA *region)
	{
		if (Real == NULL && !Take_Screen (false)) {
			return D3D_OK;
		}
		return Reset_Pending ? D3DERR_DEVICELOST : Real->Present (source, dest, window, region);
	}

	STDMETHOD_ (UINT, GetAvailableTextureMem) (void) PASS_ON_OR (GetAvailableTextureMem (), 256 * 1024 * 1024)
	STDMETHOD (ResourceManagerDiscardBytes) (DWORD bytes) PASS_ON (ResourceManagerDiscardBytes (bytes))
	STDMETHOD (GetDirect3D) (IDirect3D8 **d3d)
	{
		*d3d = D3D;
		D3D->AddRef ();
		return D3D_OK;
	}
	STDMETHOD (GetDeviceCaps) (D3DCAPS8 *caps) PASS_ON_OR (GetDeviceCaps (caps), D3D->GetDeviceCaps (Adapter, Type, caps))
	STDMETHOD (GetDisplayMode) (D3DDISPLAYMODE *mode) PASS_ON_OR (GetDisplayMode (mode), D3D->GetAdapterDisplayMode (Adapter, mode))
	STDMETHOD (GetCreationParameters) (D3DDEVICE_CREATION_PARAMETERS *info)
	{
		info->AdapterOrdinal = Adapter;
		info->DeviceType = Type;
		info->hFocusWindow = Window;
		info->BehaviorFlags = Behavior;
		return D3D_OK;
	}
	STDMETHOD (SetCursorProperties) (UINT x, UINT y, IDirect3DSurface8 *image) PASS_ON (SetCursorProperties (x, y, Real_Surface (image)))
	STDMETHOD_ (void, SetCursorPosition) (UINT x, UINT y, DWORD flags)
	{
		if (Real != NULL) {
			Real->SetCursorPosition (x, y, flags);
		}
	}
	STDMETHOD_ (BOOL, ShowCursor) (BOOL show) PASS_ON_OR (ShowCursor (show), FALSE)
	STDMETHOD (GetRasterStatus) (D3DRASTER_STATUS *status) PASS_ON_OR (GetRasterStatus (status), D3DERR_INVALIDCALL)
	STDMETHOD_ (void, SetGammaRamp) (DWORD flags, const D3DGAMMARAMP *ramp)
	{
		if (Real != NULL) {
			Real->SetGammaRamp (flags, ramp);
		}
	}
	STDMETHOD_ (void, GetGammaRamp) (D3DGAMMARAMP *ramp)
	{
		if (Real != NULL) {
			Real->GetGammaRamp (ramp);
		}
	}

	STDMETHOD (CreateAdditionalSwapChain) (D3DPRESENT_PARAMETERS *present, IDirect3DSwapChain8 **chain)
	{
		*chain = NULL;
		return (Real != NULL) ? Real->CreateAdditionalSwapChain (present, chain) : D3DERR_NOTAVAILABLE;
	}
	STDMETHOD (CreateTexture) (UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture8 **texture)
	{
		if (Real == NULL) {
			D3DDISPLAYMODE mode;
			if (width == 0 || height == 0 || FAILED (D3D->GetAdapterDisplayMode (Adapter, &mode)) ||
				 (pool != D3DPOOL_SYSTEMMEM && pool != D3DPOOL_SCRATCH &&
				  FAILED (D3D->CheckDeviceFormat (Adapter, Type, mode.Format, usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL), D3DRTYPE_TEXTURE, format))))
			{
				*texture = NULL;
				return D3DERR_INVALIDCALL;
			}
		}
		return Give_New (new StandInTextureClass (width, height, levels, usage, format, pool), texture);
	}
	STDMETHOD (CreateVolumeTexture) (UINT width, UINT height, UINT depth, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DVolumeTexture8 **texture)
	{
		*texture = NULL;
		return (Real != NULL) ? Real->CreateVolumeTexture (width, height, depth, levels, usage, format, pool, texture) : D3DERR_NOTAVAILABLE;
	}
	STDMETHOD (CreateCubeTexture) (UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DCubeTexture8 **texture)
	{
		*texture = NULL;
		return (Real != NULL) ? Real->CreateCubeTexture (edge, levels, usage, format, pool, texture) : D3DERR_NOTAVAILABLE;
	}
	STDMETHOD (CreateVertexBuffer) (UINT length, DWORD usage, DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer8 **buffer)
	{
		return Give_New (new StandInVertexBufferClass (length, usage, fvf, pool), buffer);
	}
	STDMETHOD (CreateIndexBuffer) (UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DIndexBuffer8 **buffer)
	{
		return Give_New (new StandInIndexBufferClass (length, usage, format, pool), buffer);
	}
	STDMETHOD (CreateRenderTarget) (UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples, BOOL lockable, IDirect3DSurface8 **surface)
	{
		StandInSurfaceClass *object = new StandInSurfaceClass (StandInSurfaceClass::TARGET, width, height, format, D3DPOOL_DEFAULT, D3DUSAGE_RENDERTARGET, NULL);
		object->Desc.MultiSampleType = samples;
		object->Lockable = lockable;
		return Give_New (object, surface);
	}
	STDMETHOD (CreateDepthStencilSurface) (UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE samples, IDirect3DSurface8 **surface)
	{
		StandInSurfaceClass *object = new StandInSurfaceClass (StandInSurfaceClass::DEPTH, width, height, format, D3DPOOL_DEFAULT, D3DUSAGE_DEPTHSTENCIL, NULL);
		object->Desc.MultiSampleType = samples;
		return Give_New (object, surface);
	}
	STDMETHOD (CreateImageSurface) (UINT width, UINT height, D3DFORMAT format, IDirect3DSurface8 **surface)
	{
		return Give_New (new StandInSurfaceClass (StandInSurfaceClass::IMAGE, width, height, format, D3DPOOL_SYSTEMMEM, 0, NULL), surface);
	}

	STDMETHOD (CopyRects) (IDirect3DSurface8 *source, const RECT *rects, UINT count, IDirect3DSurface8 *dest, const POINT *points)
	{
		if (Real != NULL) {
			return Real->CopyRects (Real_Surface (source), rects, count, Real_Surface (dest), points);
		}
		return Copy_Surface (static_cast<StandInSurfaceClass *> (source), rects, count, static_cast<StandInSurfaceClass *> (dest), points);
	}
	STDMETHOD (UpdateTexture) (IDirect3DBaseTexture8 *source, IDirect3DBaseTexture8 *dest)
	{
		if (Real != NULL) {
			return Real->UpdateTexture (Real_Texture (source), Real_Texture (dest));
		}
		StandInTextureClass *from = static_cast<StandInTextureClass *> (static_cast<IDirect3DTexture8 *> (source));
		StandInTextureClass *to = static_cast<StandInTextureClass *> (static_cast<IDirect3DTexture8 *> (dest));

		if (from->Levels.size () < to->Levels.size ()) {
			return D3DERR_INVALIDCALL;
		}
		size_t skip = from->Levels.size () - to->Levels.size ();
		for (size_t index = 0; index < to->Levels.size (); index ++) {
			Copy_Surface (from->Levels[index + skip], NULL, 0, to->Levels[index], NULL);
		}
		return D3D_OK;
	}
	STDMETHOD (GetFrontBuffer) (IDirect3DSurface8 *dest) PASS_ON_OR (GetFrontBuffer (Real_Surface (dest)), D3DERR_DEVICELOST)

	STDMETHOD (GetBackBuffer) (UINT index, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **surface)
	{
		if (Real != NULL && Back_Buffer->Real == NULL) {
			*surface = NULL;
			return D3DERR_DEVICELOST;
		}
		if (index != 0) {
			*surface = NULL;
			return D3DERR_INVALIDCALL;
		}
		*surface = Back_Buffer;
		Back_Buffer->AddRef ();
		return D3D_OK;
	}
	STDMETHOD (SetRenderTarget) (IDirect3DSurface8 *target, IDirect3DSurface8 *depth)
	{
		if (Real != NULL) {
			return Real->SetRenderTarget (Real_Surface (target), Real_Surface (depth));
		}
		if (target != NULL) {
			Target = static_cast<StandInSurfaceClass *> (target);
		}
		Target_Depth = static_cast<StandInSurfaceClass *> (depth);
		return D3D_OK;
	}
	STDMETHOD (GetRenderTarget) (IDirect3DSurface8 **target)
	{
		if (Real != NULL) {
			IDirect3DSurface8 *real = NULL;
			HRESULT hr = Real->GetRenderTarget (&real);
			return Give_Surface (hr, real, target);
		}
		*target = Target;
		Target->AddRef ();
		return D3D_OK;
	}
	STDMETHOD (GetDepthStencilSurface) (IDirect3DSurface8 **depth)
	{
		if (Real != NULL) {
			IDirect3DSurface8 *real = NULL;
			HRESULT hr = Real->GetDepthStencilSurface (&real);
			return Give_Surface (hr, real, depth);
		}
		*depth = Target_Depth;
		if (Target_Depth == NULL) {
			return D3DERR_NOTFOUND;
		}
		Target_Depth->AddRef ();
		return D3D_OK;
	}

	STDMETHOD (SetTransform) (D3DTRANSFORMSTATETYPE state, const D3DMATRIX *matrix)
	{
		if (Real != NULL) {
			return Real->SetTransform (state, matrix);
		}
		Transforms[state] = *matrix;
		return D3D_OK;
	}
	STDMETHOD (GetTransform) (D3DTRANSFORMSTATETYPE state, D3DMATRIX *matrix)
	{
		if (Real != NULL) {
			return Real->GetTransform (state, matrix);
		}
		if (Transforms.find (state) != Transforms.end ()) {
			*matrix = Transforms[state];
		} else {
			::ZeroMemory (matrix, sizeof (*matrix));
			matrix->_11 = matrix->_22 = matrix->_33 = matrix->_44 = 1.0F;
		}
		return D3D_OK;
	}
	STDMETHOD (MultiplyTransform) (D3DTRANSFORMSTATETYPE state, const D3DMATRIX *matrix) PASS_ON_OR (MultiplyTransform (state, matrix), D3DERR_INVALIDCALL)
	STDMETHOD (SetViewport) (const D3DVIEWPORT8 *viewport)
	{
		if (Real != NULL) {
			return Real->SetViewport (viewport);
		}
		Viewport = *viewport;
		Has_Viewport = true;
		return D3D_OK;
	}
	STDMETHOD (GetViewport) (D3DVIEWPORT8 *viewport)
	{
		if (Real != NULL) {
			return Real->GetViewport (viewport);
		}
		if (Has_Viewport) {
			*viewport = Viewport;
		} else {
			D3DVIEWPORT8 whole = { 0, 0, Present_Info.BackBufferWidth, Present_Info.BackBufferHeight, 0.0F, 1.0F };
			*viewport = whole;
		}
		return D3D_OK;
	}
	STDMETHOD (SetMaterial) (const D3DMATERIAL8 *material)
	{
		if (Real != NULL) {
			return Real->SetMaterial (material);
		}
		Material = *material;
		Has_Material = true;
		return D3D_OK;
	}
	STDMETHOD (GetMaterial) (D3DMATERIAL8 *material)
	{
		if (Real != NULL) {
			return Real->GetMaterial (material);
		}
		::ZeroMemory (material, sizeof (*material));
		if (Has_Material) {
			*material = Material;
		}
		return D3D_OK;
	}
	STDMETHOD (SetLight) (DWORD index, const D3DLIGHT8 *light)
	{
		if (Real != NULL) {
			return Real->SetLight (index, light);
		}
		Lights[index] = *light;
		return D3D_OK;
	}
	STDMETHOD (GetLight) (DWORD index, D3DLIGHT8 *light)
	{
		if (Real != NULL) {
			return Real->GetLight (index, light);
		}
		if (Lights.find (index) == Lights.end ()) {
			return D3DERR_INVALIDCALL;
		}
		*light = Lights[index];
		return D3D_OK;
	}
	STDMETHOD (LightEnable) (DWORD index, BOOL enable)
	{
		if (Real != NULL) {
			return Real->LightEnable (index, enable);
		}
		Light_Enables[index] = enable;
		return D3D_OK;
	}
	STDMETHOD (GetLightEnable) (DWORD index, BOOL *enable)
	{
		if (Real != NULL) {
			return Real->GetLightEnable (index, enable);
		}
		*enable = (Light_Enables.find (index) != Light_Enables.end ()) ? Light_Enables[index] : FALSE;
		return D3D_OK;
	}
	STDMETHOD (SetClipPlane) (DWORD index, const float *plane) PASS_ON (SetClipPlane (index, plane))
	STDMETHOD (GetClipPlane) (DWORD index, float *plane) PASS_ON_OR (GetClipPlane (index, plane), D3DERR_INVALIDCALL)
	STDMETHOD (SetRenderState) (D3DRENDERSTATETYPE state, DWORD value)
	{
		if (Real != NULL) {
			return Real->SetRenderState (state, value);
		}
		Render_States[state] = value;
		return D3D_OK;
	}
	STDMETHOD (GetRenderState) (D3DRENDERSTATETYPE state, DWORD *value)
	{
		if (Real != NULL) {
			return Real->GetRenderState (state, value);
		}
		*value = (Render_States.find (state) != Render_States.end ()) ? Render_States[state] : 0;
		return D3D_OK;
	}
	STDMETHOD (SetTextureStageState) (DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
	{
		if (Real != NULL) {
			return Real->SetTextureStageState (stage, type, value);
		}
		Stage_States[(stage << 16) | type] = value;
		return D3D_OK;
	}
	STDMETHOD (GetTextureStageState) (DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD *value)
	{
		if (Real != NULL) {
			return Real->GetTextureStageState (stage, type, value);
		}
		DWORD key = (stage << 16) | type;
		*value = (Stage_States.find (key) != Stage_States.end ()) ? Stage_States[key] : 0;
		return D3D_OK;
	}
	STDMETHOD (BeginStateBlock) (void) PASS_ON_OR (BeginStateBlock (), D3DERR_NOTAVAILABLE)
	STDMETHOD (EndStateBlock) (DWORD *token) PASS_ON_OR (EndStateBlock (token), D3DERR_NOTAVAILABLE)
	STDMETHOD (ApplyStateBlock) (DWORD token) PASS_ON_OR (ApplyStateBlock (token), D3DERR_NOTAVAILABLE)
	STDMETHOD (CaptureStateBlock) (DWORD token) PASS_ON_OR (CaptureStateBlock (token), D3DERR_NOTAVAILABLE)
	STDMETHOD (DeleteStateBlock) (DWORD token) PASS_ON_OR (DeleteStateBlock (token), D3DERR_NOTAVAILABLE)
	STDMETHOD (CreateStateBlock) (D3DSTATEBLOCKTYPE type, DWORD *token) PASS_ON_OR (CreateStateBlock (type, token), D3DERR_NOTAVAILABLE)
	STDMETHOD (SetClipStatus) (const D3DCLIPSTATUS8 *status) PASS_ON (SetClipStatus (status))
	STDMETHOD (GetClipStatus) (D3DCLIPSTATUS8 *status) PASS_ON_OR (GetClipStatus (status), D3DERR_INVALIDCALL)
	STDMETHOD (GetTexture) (DWORD, IDirect3DBaseTexture8 **texture)
	{
		*texture = NULL;
		return D3DERR_NOTAVAILABLE;
	}
	STDMETHOD (SetTexture) (DWORD stage, IDirect3DBaseTexture8 *texture) PASS_ON (SetTexture (stage, Real_Texture (texture)))
	STDMETHOD (ValidateDevice) (DWORD *passes)
	{
		if (Real != NULL) {
			return Real->ValidateDevice (passes);
		}
		*passes = 1;
		return D3D_OK;
	}
	STDMETHOD (GetInfo) (DWORD id, void *info, DWORD size) PASS_ON_OR (GetInfo (id, info, size), S_FALSE)
	STDMETHOD (SetPaletteEntries) (UINT index, const PALETTEENTRY *entries) PASS_ON (SetPaletteEntries (index, entries))
	STDMETHOD (GetPaletteEntries) (UINT index, PALETTEENTRY *entries) PASS_ON_OR (GetPaletteEntries (index, entries), D3DERR_INVALIDCALL)
	STDMETHOD (SetCurrentTexturePalette) (UINT index) PASS_ON (SetCurrentTexturePalette (index))
	STDMETHOD (GetCurrentTexturePalette) (UINT *index) PASS_ON_OR (GetCurrentTexturePalette (index), D3DERR_INVALIDCALL)

	STDMETHOD (BeginScene) (void) PASS_ON (BeginScene ())
	STDMETHOD (EndScene) (void) PASS_ON (EndScene ())
	STDMETHOD (Clear) (DWORD count, const D3DRECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil)
		PASS_ON (Clear (count, rects, flags, color, z, stencil))
	STDMETHOD (DrawPrimitive) (D3DPRIMITIVETYPE type, UINT start, UINT count) PASS_ON (DrawPrimitive (type, start, count))
	STDMETHOD (DrawIndexedPrimitive) (D3DPRIMITIVETYPE type, UINT min_index, UINT vertices, UINT start, UINT count)
		PASS_ON (DrawIndexedPrimitive (type, min_index, vertices, start, count))
	STDMETHOD (DrawPrimitiveUP) (D3DPRIMITIVETYPE type, UINT count, const void *data, UINT stride) PASS_ON (DrawPrimitiveUP (type, count, data, stride))
	STDMETHOD (DrawIndexedPrimitiveUP) (D3DPRIMITIVETYPE type, UINT min_index, UINT vertices, UINT count, const void *indices, D3DFORMAT format, const void *data, UINT stride)
		PASS_ON (DrawIndexedPrimitiveUP (type, min_index, vertices, count, indices, format, data, stride))
	STDMETHOD (ProcessVertices) (UINT source, UINT dest, UINT count, IDirect3DVertexBuffer8 *buffer, DWORD flags)
		PASS_ON_OR (ProcessVertices (source, dest, count, (buffer != NULL) ? static_cast<StandInVertexBufferClass *> (buffer)->Real : NULL, flags), D3DERR_NOTAVAILABLE)
	STDMETHOD (SetStreamSource) (UINT stream, IDirect3DVertexBuffer8 *buffer, UINT stride)
		PASS_ON (SetStreamSource (stream, (buffer != NULL) ? static_cast<StandInVertexBufferClass *> (buffer)->Real : NULL, stride))
	STDMETHOD (GetStreamSource) (UINT, IDirect3DVertexBuffer8 **buffer, UINT *)
	{
		*buffer = NULL;
		return D3DERR_NOTAVAILABLE;
	}
	STDMETHOD (SetIndices) (IDirect3DIndexBuffer8 *buffer, UINT base)
		PASS_ON (SetIndices ((buffer != NULL) ? static_cast<StandInIndexBufferClass *> (buffer)->Real : NULL, base))
	STDMETHOD (GetIndices) (IDirect3DIndexBuffer8 **buffer, UINT *)
	{
		*buffer = NULL;
		return D3DERR_NOTAVAILABLE;
	}

	STDMETHOD (CreateVertexShader) (const DWORD *declaration, const DWORD *code, DWORD *handle, DWORD usage)
		PASS_ON_OR (CreateVertexShader (declaration, code, handle, usage), D3DERR_NOTAVAILABLE)
	STDMETHOD (SetVertexShader) (DWORD handle)
	{
		if (Real != NULL) {
			return Real->SetVertexShader (handle);
		}
		Vertex_Shader = handle;
		return D3D_OK;
	}
	STDMETHOD (GetVertexShader) (DWORD *handle)
	{
		if (Real != NULL) {
			return Real->GetVertexShader (handle);
		}
		*handle = Vertex_Shader;
		return D3D_OK;
	}
	STDMETHOD (DeleteVertexShader) (DWORD handle) PASS_ON (DeleteVertexShader (handle))
	STDMETHOD (SetVertexShaderConstant) (DWORD index, const void *data, DWORD count) PASS_ON (SetVertexShaderConstant (index, data, count))
	STDMETHOD (GetVertexShaderConstant) (DWORD index, void *data, DWORD count) PASS_ON_OR (GetVertexShaderConstant (index, data, count), D3DERR_INVALIDCALL)
	STDMETHOD (GetVertexShaderDeclaration) (DWORD handle, void *data, DWORD *size) PASS_ON_OR (GetVertexShaderDeclaration (handle, data, size), D3DERR_INVALIDCALL)
	STDMETHOD (GetVertexShaderFunction) (DWORD handle, void *data, DWORD *size) PASS_ON_OR (GetVertexShaderFunction (handle, data, size), D3DERR_INVALIDCALL)
	STDMETHOD (CreatePixelShader) (const DWORD *code, DWORD *handle) PASS_ON_OR (CreatePixelShader (code, handle), D3DERR_NOTAVAILABLE)
	STDMETHOD (SetPixelShader) (DWORD handle) PASS_ON (SetPixelShader (handle))
	STDMETHOD (GetPixelShader) (DWORD *handle)
	{
		*handle = 0;
		return (Real != NULL) ? Real->GetPixelShader (handle) : D3D_OK;
	}
	STDMETHOD (DeletePixelShader) (DWORD handle) PASS_ON (DeletePixelShader (handle))
	STDMETHOD (SetPixelShaderConstant) (DWORD index, const void *data, DWORD count) PASS_ON (SetPixelShaderConstant (index, data, count))
	STDMETHOD (GetPixelShaderConstant) (DWORD index, void *data, DWORD count) PASS_ON_OR (GetPixelShaderConstant (index, data, count), D3DERR_INVALIDCALL)
	STDMETHOD (GetPixelShaderFunction) (DWORD handle, void *data, DWORD *size) PASS_ON_OR (GetPixelShaderFunction (handle, data, size), D3DERR_INVALIDCALL)
	STDMETHOD (DrawRectPatch) (UINT handle, const float *segments, const D3DRECTPATCH_INFO *info) PASS_ON (DrawRectPatch (handle, segments, info))
	STDMETHOD (DrawTriPatch) (UINT handle, const float *segments, const D3DTRIPATCH_INFO *info) PASS_ON (DrawTriPatch (handle, segments, info))
	STDMETHOD (DeletePatch) (UINT handle) PASS_ON (DeletePatch (handle))

	IDirect3DDevice8 *					Real;
	LONG										Refs;
	IDirect3D8 *							D3D;
	UINT										Adapter;
	D3DDEVTYPE								Type;
	HWND										Window;
	DWORD										Behavior;
	D3DPRESENT_PARAMETERS				Present_Info;
	bool										Reset_Pending;
	DWORD										Last_Try;
	volatile LONG							Locks;
	DWORD										Thread;
	CRITICAL_SECTION						Guard;
	std::set<StandInResourceClass *>		Resources;
	StandInSurfaceClass *							Back_Buffer;
	StandInSurfaceClass *							Depth_Buffer;
	StandInSurfaceClass *							Target;
	StandInSurfaceClass *							Target_Depth;
	std::map<DWORD, DWORD>				Render_States;
	std::map<DWORD, DWORD>				Stage_States;
	std::map<DWORD, D3DMATRIX>			Transforms;
	std::map<DWORD, D3DLIGHT8>			Lights;
	std::map<DWORD, BOOL>				Light_Enables;
	DWORD										Vertex_Shader;
	bool										Has_Material;
	D3DMATERIAL8							Material;
	bool										Has_Viewport;
	D3DVIEWPORT8							Viewport;
};


void
Register (StandInResourceClass *resource, bool add)
{
	if (TheDevice == NULL) {
		return ;
	}
	::EnterCriticalSection (&TheDevice->Guard);
	if (add) {
		TheDevice->Resources.insert (resource);
	} else {
		TheDevice->Resources.erase (resource);
	}
	::LeaveCriticalSection (&TheDevice->Guard);
	return ;
}


void
Hold_Device (bool hold)
{
	if (TheDevice != NULL) {
		if (hold) {
			TheDevice->AddRef ();
		} else {
			TheDevice->Release ();
		}
	}
	return ;
}


HRESULT
Return_Device (IDirect3DDevice8 **device)
{
	*device = TheDevice;
	if (TheDevice == NULL) {
		return D3DERR_INVALIDCALL;
	}
	TheDevice->AddRef ();
	return D3D_OK;
}


void
Count_Lock (int change)
{
	if (TheDevice != NULL) {
		::InterlockedExchangeAdd (&TheDevice->Locks, change);
	}
	return ;
}


IDirect3DDevice8 *
Create_Stand_In (IDirect3D8 *d3d, UINT adapter, D3DDEVTYPE type, HWND window, DWORD behavior, const D3DPRESENT_PARAMETERS &present)
{
	return (TheDevice == NULL) ? new StandInDeviceClass (d3d, adapter, type, window, behavior, present) : NULL;
}

}


void
EditorStandInDeviceClass::Allow (void)
{
	DX8Wrapper::Set_Device_Fallback (Create_Stand_In);
	return ;
}


bool
EditorStandInDeviceClass::Is_Waiting (void)
{
	return TheDevice != NULL && TheDevice->Real == NULL;
}


bool
EditorStandInDeviceClass::Try_Real_Device (void)
{
	return TheDevice == NULL || TheDevice->Take_Screen (true);
}
