# Runtime interface declarations

Only the public interface headers and licenses are vendored. No dummy DLLs or
proprietary game binaries are committed. These declarations are used to link
against a user's own x86 runtime DLLs; complete gameplay compatibility remains
to be verified.

* `bink/bink.h` and license: https://github.com/TheSuperHackers/bink-sdk-stub
  commit `f661603abeb4edace21a8a89ddd23587b76f0fc6`.
* `miles/mss.h` and license: https://github.com/TheSuperHackers/miles-sdk-stub
  commit `6e32700d7ba4b4713a03bf1f5ffc3b0ac8d17264`.
  Renegade uses the `MILES_NOFLOAT` variant of this interface.

* `directx8/`: Wine 10.0 public Direct3D 8 and DirectX file interfaces, from
  https://github.com/wine-mirror/wine/tree/wine-10.0/include, with LGPL 2.1 license.

Header copyrights and license notices are retained. The Miles header is adapted
to Renegade's 32-bit integer provider, file, and user-data handles. The automatic
shutdown macro is omitted because WWAudioClass owns the runtime lifetime.

The original generated WOL GUID translation units missing from EA's checkout
were restored from OpenW3D commit `dbd77b71a57f19dfc2618babb6df989954f2651a`:
`Code/wolapi/WOLAPI_i.c` and `Code/WOLBrowser/WOLBrowser_i.c`. This does not
replace the engine with the OpenW3D fork.
