from pathlib import Path
import hashlib
p=Path(__file__).resolve().parents[1]/'.local/sources/SDL/src/sensor/android/SDL_androidsensor.c'
b=p.read_bytes()
if hashlib.sha256(b).hexdigest()=='c9a40cfc1843a9310c9fe76dcc13d89f146a10097a8e33df709834c882c944a1':print('SDL_COMPAT_ALREADY_APPLIED')
else:
    assert hashlib.sha256(b).hexdigest()=='04becf2fef02a68da76024f260442b98234d7dd7423c84efafbe3267daed5663','SDL source drift'
    changed=b.replace(b'if (ALooper_pollAll(0, NULL, &events, (void**)&source)',b'/* Local Android NDK29 compatibility: pollAll is unavailable. */\n    if (ALooper_pollOnce(0, NULL, &events, (void**)&source)')
    assert hashlib.sha256(changed).hexdigest()=='c9a40cfc1843a9310c9fe76dcc13d89f146a10097a8e33df709834c882c944a1'
    p.write_bytes(changed);print('SDL_COMPAT_APPLIED')
