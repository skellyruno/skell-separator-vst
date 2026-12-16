# Build recovery and qualification
The December 15 header candidate's Windows and real editor workflows failed before C++ compilation: the historical skell-vst-template URL required authentication. Connector inspection confirmed the replacement skellcore-vst-template is private and contains the exact existing pinned commit eb56702153c4373799a4e8e2663e0f158c0115a6. No private code is vendored or disclosed.
- CI requires a repository Actions secret SKELL_CORE_READ_TOKEN with fine-grained contents read access only to skellyruno/skellcore-vst-template. Never paste this credential in a chat or commit it.
- Same-repository PR jobs only; fork PRs cannot access the dependency credential. Checkout uses persist-credentials:false.
- Offline configure: -DSKELL_CORE_SOURCE_DIR=/path/to/pinned/template -DJUCE_PATH=/path/to/JUCE-8.0.12. Both normal and renderer targets reuse the same checkout.
- Monitor queue smoke test independently compiled locally with -std=c++17 -O2 -Wall -Wextra -Werror -pedantic, source and test Git blobs 5d975afff4ef4ac4967a73b5982cd3c2c8668b08 and db77899722c371d5f1b892d8f77365e7f60cd11e, passed. No native editor or VST3 build has been verified on the changed source.
- New screenshot scenes exercise actual generated test signal, active header, monitor and empty file workspace. Native renderer build must pass before claiming screenshots.
- Native drag starts on a drag gesture, references a permanent explicit export, and remains unqualified in physical FL Studio. Atomic WAV publishing uses hard links to avoid overwrites; unsupported filesystems fail closed.
