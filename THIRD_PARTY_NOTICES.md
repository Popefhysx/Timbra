# Third-party software

## DeepFilterNet (Voice Clean)

Timbra bundles the `deep-filter` command-line tool from DeepFilterNet v0.5.6
(https://github.com/Rikorose/DeepFilterNet), unmodified, with its built-in DeepFilterNet3 model.
`build.sh` downloads it from that project's GitHub release and checks its SHA-256 before use.

DeepFilterNet is dual-licensed under the MIT License and the Apache License 2.0.

    The MIT License (MIT)
    Copyright (c) 2021 Hendrik Schröter

    Permission is hereby granted, free of charge, to any person obtaining a copy of
    this software and associated documentation files (the "Software"), to deal in
    the Software without restriction, including without limitation the rights to
    use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
    the Software, and to permit persons to whom the Software is furnished to do so,
    subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all
    copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
    FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
    COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
    IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
    CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## demucs.cpp and Demucs (Split Stems)

Split Stems runs Meta's Demucs v4 model (htdemucs, 4 sources; https://github.com/facebookresearch/demucs,
MIT License, Copyright (c) Meta Platforms, Inc. and affiliates) through demucs.cpp
(https://github.com/sevagh/demucs.cpp, MIT License), built by `build.sh` at commit
4edae497a114de1ccb17ac9b4a2b8fc0144714d7 into the `recorder-stems` tool together with Timbra's own
wrapper (Tools/stems/recorder_stems.cpp). The converted weights (ggml-model-htdemucs-4s-f16.bin) come
from https://huggingface.co/datasets/Retrobear/demucs.cpp and are checked against their SHA-256.

    MIT License

    Copyright (c) 2023 Sevag H

    Permission is hereby granted, free of charge, to any person obtaining a copy
    of this software and associated documentation files (the "Software"), to deal
    in the Software without restriction, including without limitation the rights
    to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
    copies of the Software, and to permit persons to whom the Software is
    furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all
    copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
    AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
    LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
    OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
    SOFTWARE.

## Eigen (used to build the stem separator)

Eigen (https://eigen.tuxfamily.org) is licensed under the Mozilla Public License 2.0
(https://www.mozilla.org/MPL/2.0/). Timbra uses it unmodified; its source is available from
https://gitlab.com/libeigen/eigen at commit dd8c71e62852b2fe429edb6682ac91fd1c578a26.

## JUCE (Windows version)

The Windows version (`windows/`) is built with JUCE 8 (https://juce.com,
https://github.com/juce-framework/JUCE), used under the GNU AGPLv3, which is why Timbra is licensed
under the AGPLv3.

JUCE includes the Steinberg VST3 SDK (version 3.8, MIT licence, Copyright Steinberg Media
Technologies GmbH), which the Windows version uses to host VST3 plugins on the master output.
VST is a trademark of Steinberg Media Technologies GmbH.


## ASIO SDK (Windows version)

The Windows version can talk to ASIO audio drivers through Steinberg's ASIO SDK 2.3.4
(https://www.steinberg.net/developers/). The release workflow downloads the SDK from Steinberg and
checks it against a pinned SHA-256; it is not redistributed in this repository. The SDK is
dual-licensed, and Timbra uses it under the GNU General Public License v3 option, which is
compatible with Timbra's AGPLv3.

ASIO is a trademark of Steinberg Media Technologies GmbH.
