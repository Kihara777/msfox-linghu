// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// AppRun — static (musl) launcher for the linghu-qt AppImage.
//
// It finds its own AppDir from /proc/self/exe, points Qt and fontconfig at the
// bundled resources, then execs the bundled glibc loader explicitly so the
// process does not care whether the host has /lib64/ld-linux-x86-64.so.2, FUSE,
// or (on NixOS) a global /nix/store — everything it loads comes from AppDir.
//
// Build: $CC -static -Os -s apprun.c -o AppRun   (see default.nix)
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static void mkdir_p(const char *path, mode_t mode)
{
    char tmp[PATH_MAX];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp))
        return;
    memcpy(tmp, path, len + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, mode);
            *p = '/';
        }
    }
    mkdir(tmp, mode);
}

int main(int argc, char **argv)
{
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n <= 0) {
        perror("AppRun: readlink /proc/self/exe");
        return 127;
    }
    self[n] = '\0';
    char *slash = strrchr(self, '/');
    if (!slash) {
        fprintf(stderr, "AppRun: cannot determine AppDir from %s\n", self);
        return 127;
    }
    *slash = '\0';
    const char *appdir = self;

    if (getenv("LINGHU_QT_APPRUN_DEBUG"))
        fprintf(stderr, "AppRun: appdir=%s\n", appdir);

    char path[PATH_MAX * 2];
    snprintf(path, sizeof(path), "%s/usr/lib/qt6/plugins", appdir);
    setenv("QT_PLUGIN_PATH", path, 1);
    snprintf(path, sizeof(path), "%s/usr/lib/qt6/plugins/platforms", appdir);
    setenv("QT_QPA_PLATFORM_PLUGIN_PATH", path, 1);

    const char *xdg = getenv("XDG_DATA_DIRS");
    if (xdg && *xdg) {
        snprintf(path, sizeof(path), "%s/usr/share:%s", appdir, xdg);
    } else {
        snprintf(path, sizeof(path), "%s/usr/share:/usr/local/share:/usr/share", appdir);
    }
    setenv("XDG_DATA_DIRS", path, 1);

    /* Bundled glibc iconv modules (only used when a non-UTF-8 conversion is asked for). */
    snprintf(path, sizeof(path), "%s/lib/gconv", appdir);
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
        setenv("GCONV_PATH", path, 1);

    /*
     * Bundled fontconfig configuration. The AppDir path is only known at run
     * time (the runtime mounts it under a random /tmp/.mount_* directory), so a
     * static fonts.conf cannot contain it; generate one per user instead.
     * Fonts all live in AppDir/usr/share/fonts; cache goes to /tmp.
     */
    char fdir[PATH_MAX], fconf[PATH_MAX];
    snprintf(fdir, sizeof(fdir), "/tmp/linghu-qt-%u", (unsigned)getuid());
    mkdir_p(fdir, 0700);
    snprintf(fconf, sizeof(fconf), "%s/fonts.conf", fdir);
    FILE *fp = fopen(fconf, "w");
    if (fp) {
        fprintf(fp,
                "<?xml version=\"1.0\"?>\n"
                "<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n"
                "<fontconfig>\n"
                "  <dir>%s/usr/share/fonts</dir>\n"
                "  <cachedir>%s/cache</cachedir>\n"
                "  <match target=\"pattern\">\n"
                "    <test qual=\"any\" name=\"family\"><string>sans-serif</string></test>\n"
                "    <edit name=\"family\" mode=\"assign\" binding=\"same\"><string>WenQuanYi Zen Hei</string></edit>\n"
                "  </match>\n"
                "  <match target=\"pattern\">\n"
                "    <test qual=\"any\" name=\"family\"><string>serif</string></test>\n"
                "    <edit name=\"family\" mode=\"assign\" binding=\"same\"><string>WenQuanYi Zen Hei</string></edit>\n"
                "  </match>\n"
                "  <match target=\"pattern\">\n"
                "    <test qual=\"any\" name=\"family\"><string>monospace</string></test>\n"
                "    <edit name=\"family\" mode=\"assign\" binding=\"same\"><string>WenQuanYi Zen Hei Mono</string></edit>\n"
                "  </match>\n"
                "</fontconfig>\n",
                appdir, fdir);
        fclose(fp);
        setenv("FONTCONFIG_FILE", fconf, 1);
    }

    char loader[PATH_MAX], exe[PATH_MAX], libpath[PATH_MAX];
    snprintf(loader, sizeof(loader), "%s/lib/ld-linux-x86-64.so.2", appdir);
    snprintf(libpath, sizeof(libpath), "%s/lib", appdir);

    /* --linghud: run the bundled linghud daemon with AppDir glibc/libs (for the systemd unit). */
    int first = 1;
    if (argc > 1 && strcmp(argv[1], "--linghud") == 0) {
        snprintf(exe, sizeof(exe), "%s/usr/libexec/linghud", appdir);
        first = 2;
        if (access(exe, X_OK) != 0) {
            fprintf(stderr, "AppRun: %s missing\n", exe);
            return 127;
        }
    } else if (argc > 1 && strcmp(argv[1], "--install-service") == 0) {
        /* Needs root: invoked by the qt "install service" button via pkexec, or sudo. */
        char script[PATH_MAX];
        snprintf(script, sizeof(script), "%s/usr/libexec/install-service.sh", appdir);
        char *sargs[4];
        sargs[0] = "/bin/sh";
        sargs[1] = script;
        sargs[2] = (char *)appdir;
        sargs[3] = NULL;
        execv("/bin/sh", sargs);
        fprintf(stderr, "AppRun: exec /bin/sh failed: %s\n", strerror(errno));
        return 127;
    } else {
        snprintf(exe, sizeof(exe), "%s/usr/bin/linghu-qt", appdir);
    }

    char **args = calloc((size_t)argc + 8, sizeof(char *));
    if (!args) {
        perror("AppRun: calloc");
        return 127;
    }
    int i = 0;
    args[i++] = loader;
    args[i++] = "--inhibit-cache";
    args[i++] = "--library-path";
    args[i++] = libpath;
    args[i++] = exe;
    for (int j = first; j < argc; j++)
        args[i++] = argv[j];
    args[i] = NULL;

    execv(loader, args);
    fprintf(stderr, "AppRun: exec %s failed: %s\n", loader, strerror(errno));
    return 127;
}
