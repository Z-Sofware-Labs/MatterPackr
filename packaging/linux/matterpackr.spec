Name:           matterpackr
Version:        3.2.5
Release:        1%{?dist}
Summary:        Modern Multi-Threaded Compression & Archive Utility
License:        Proprietary
URL:            https://github.com/Z-Sofware-Labs/MatterPackr
AutoReqProv:    no

%description
Modern, fast, and multi-threaded desktop compression and archive tool built with Qt 6.

%install
mkdir -p %{buildroot}/usr/bin
mkdir -p %{buildroot}/usr/share/applications
mkdir -p %{buildroot}/usr/share/icons/hicolor/256x256/apps
mkdir -p %{buildroot}/usr/share/icons/hicolor/256x256/mimetypes

install -m 755 %{workspace_root}/native-qt/build/MatterPackr %{buildroot}/usr/bin/MatterPackr
install -m 644 %{workspace_root}/packaging/linux/matterpackr.desktop %{buildroot}/usr/share/applications/matterpackr.desktop
install -m 644 %{workspace_root}/native-qt/resources/app.png %{buildroot}/usr/share/icons/hicolor/256x256/apps/matterpackr.png
cp %{workspace_root}/packaging/linux/icons/hicolor/256x256/mimetypes/*.png %{buildroot}/usr/share/icons/hicolor/256x256/mimetypes/

%files
/usr/bin/MatterPackr
/usr/share/applications/matterpackr.desktop
/usr/share/icons/hicolor/256x256/apps/matterpackr.png
/usr/share/icons/hicolor/256x256/mimetypes/*.png

%changelog
* Sat Jan 02 2027 Z Software Labs - 3.2.5-1
- Release version 3.2.5
* Fri Jan 01 2027 Z Software Labs - 3.2.4-1
- Release version 3.2.4
* Sat Dec 26 2026 Z Software Labs - 3.2.3-1
- Release version 3.2.3
* Mon Dec 21 2026 Z Software Labs - 3.2.2-1
- Release version 3.2.2
* Sat Dec 19 2026 Z Software Labs - 3.2.1-1
- Release version 3.2.1
* Sun Dec 13 2026 Z Software Labs - 3.2.0-1
- Release version 3.2.0
* Wed Nov 11 2026 Z Software Labs - 3.1.6-1
- Release version 3.1.6
* Sun Nov 08 2026 Z Software Labs - 3.1.5-1
- Release version 3.1.5
* Sun Nov 08 2026 Z Software Labs - 3.1.4-1
- Release version 3.1.4
* Sat Nov 07 2026 Z Software Labs - 3.1.3-1
- Release version 3.1.3
* Sat Nov 07 2026 Z Software Labs - 3.1.2-1
- Release version 3.1.2
* Sat Nov 07 2026 Z Software Labs - 3.1.1-1
- Release version 3.1.1
* Sat Nov 07 2026 Z Software Labs - 3.1.0-1
- Release version 3.1.0
* Sat Nov 07 2026 Z Software Labs - 3.0.15-1
- Release version 3.0.15
* Sat Nov 07 2026 Z Software Labs - 3.0.14-1
- Release version 3.0.14
* Thu Nov 05 2026 Z Software Labs - 3.0.13-1
- Release version 3.0.13
* Sat Oct 31 2026 Z Software Labs - 3.0.12-1
- Release version 3.0.12
* Fri Oct 30 2026 Z Software Labs - 3.0.11-1
- Release version 3.0.11
