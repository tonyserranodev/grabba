Qt 6 notices
============

Grabba bundles Qt 6.12 as dynamically linked DLLs, deployed by windeployqt.

Qt is available under the LGPLv3 (see LGPL-3.0-only.txt) or GPLv3 (see
GPL-3.0-only.txt). Grabba uses the LGPLv3 option: the Qt DLLs stay separate
files beside grabba.exe, so they can be replaced with a modified Qt build.

Qt source: https://code.qt.io/cgit/qt/
Qt licence page: https://www.qt.io/licensing/open-source-lgpl-obligations
Third-party notices used by Qt: https://doc.qt.io/qt-6/licenses-used-in-qt.html

The Qt version is the one printed in the workflow's Install Qt step and is
visible in the Qt DLLs' file properties.
