# zlib public headers

`zlib.h`, the portable default `zconf.h`, and LICENSE are copied unchanged from
madler/zlib tag v1.3.1. No implementation sources or additional binary are included.

These headers are a fallback for dependency SDK archives that omit a usable pair
of public/configuration headers. The engine continues linking the SDK's standard,
unprefixed zlib 1.x archive using its stable public compression API. SDKs with a
custom symbol prefix, nonstandard ABI or private structure changes require their
own matching exported headers; they are not supported by this fallback.

Source builds continue using standalone zlib's generated configuration headers.
