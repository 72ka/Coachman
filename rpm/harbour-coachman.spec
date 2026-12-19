Name:       harbour-coachman
Summary:    Android Auto projection for Sailfish OS
Version:    0.1.0
Release:    1
License:    GPLv3+
URL:        https://github.com/IsaakRichards/Coachman
Source0:    %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.6
BuildRequires:  pkgconfig(sailfishapp) >= 1.0.2
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  pkgconfig(Qt5Network)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(gstreamer-1.0)
BuildRequires:  pkgconfig(gstreamer-app-1.0)
BuildRequires:  pkgconfig(gstreamer-video-1.0)
BuildRequires:  pkgconfig(openssl)

Requires:   sailfishsilica-qt5 >= 0.10.9
Requires(post): systemd
Requires(preun): systemd
Requires(postun): systemd
Requires:   gstreamer1.0-plugins-base
Requires:   gstreamer1.0-plugins-bad
# The hardware H.264 encoder (droidvenc) comes from gstreamer1.0-droid, which phones ship with.

%description
Coachman puts a Sailfish OS phone on a car's Android Auto screen. It speaks
the Android Auto projection protocol to the head unit over wireless (Bluetooth
+ Wi-Fi) or USB, and streams H.264 video to the car. Wired mode uses a small
root helper (coachman-usbd) that turns the USB port into an Android accessory.

%prep
%setup -q -n %{name}-%{version}

%build
# Bundle OpenSSL 3, linked statically. Sailfish OS 5.x phones (the Commodore Callback 8020 on
# 5.3, for one) carry only libcrypto.so.3, while older SDK targets link against OpenSSL 1.1, so
# a dynamically linked build may not install. CI drops the source in as openssl.tar.gz; a
# build without it falls back to the target's own OpenSSL.
OSSL_ARGS=""
if [ -f openssl.tar.gz ]; then
    rm -rf ossl-src ossl && mkdir -p ossl-src
    tar -xzf openssl.tar.gz -C ossl-src --strip-components=1
    # The SDK's Perl lacks IPC::Cmd, which OpenSSL's Configure needs; a small stand-in is in rpm/perl.
    export PERL5LIB="$PWD/rpm/perl${PERL5LIB:+:$PERL5LIB}"
    ( cd ossl-src && \
      ./config no-shared no-tests no-docs --prefix="$PWD/../ossl" --libdir=lib && \
      make %{?_smp_mflags} build_libs && \
      make install_dev )
    OSSL_ARGS="-DOPENSSL_ROOT_DIR=$PWD/ossl -DOPENSSL_USE_STATIC_LIBS=TRUE"
fi
mkdir -p build
cd build
cmake .. $OSSL_ARGS \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_BUILD_TYPE=Release \
    -DCOACHMAN_BUILD_APP=ON \
    -DCOACHMAN_BUILD_TESTS=OFF \
    -DCOACHMAN_BUILD_TOOLS=OFF \
    -DCOACHMAN_BUILD_USBD=ON
make %{?_smp_mflags}

%install
rm -rf %{buildroot}
cd build
make install DESTDIR=%{buildroot}

%post
systemctl daemon-reload || :
systemctl enable coachman-usbd.service || :
systemctl restart coachman-usbd.service || :

%preun
if [ $1 -eq 0 ]; then
    systemctl stop coachman-usbd.service || :
    systemctl disable coachman-usbd.service || :
fi

%postun
systemctl daemon-reload || :

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
/usr/libexec/%{name}/coachman-usbd
/usr/lib/systemd/system/coachman-usbd.service
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png
