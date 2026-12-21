# npu-cleanroom-kit

An open toolchain setup, headers and RPC dispatcher for building programs that run on the NPU (Hexagon DSP) in Snapdragon phones, using only open-source tools (upstream LLVM/clang and lld) and public documentation.

It is the build kit for the NPU prompt-reading path of [TritSpeed](https://github.com/hilather/tritspeed-android). The NPU kernels themselves live in that repository; this kit is what they are compiled and linked with.

## Clean-room rule

Everything here is written from public documents, open-source code under compatible licences, and the observed behaviour of the device. No vendor SDK files, headers, generated code or documentation behind a sign-in are used, copied or consulted, and contributors who have read them do not write code here.

## Status

Empty: work starts from the project's written spec.

## Licence

MIT, see [LICENSE](LICENSE). Hexagon and Snapdragon are trademarks of Qualcomm Incorporated; this project is not affiliated with or endorsed by Qualcomm.
