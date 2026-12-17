/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Override com.apple.audio.virtualaudio.plist after qcom_boot_watchdog_policy so
 * iPadOS 18 (22G100) uses supported ProductIDOverride=2028 and an AcousticIDFolder
 * present in its /Library/Audio/Tunings image (AID2021) when audio >= 5. */
static void
qp_boot_audio_prefs(proc_t p, user_addr_t scratch)
{
	int audio_mode = 0;
	if (!PE_parse_boot_argn("audio", &audio_mode, sizeof(audio_mode)) || audio_mode < 5) {
		return;
	}
	static const char plist[] =
	    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
	    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
	    "<plist version=\"1.0\">\n"
	    "<dict>\n"
	    "<key>ProductIDOverride</key>\n"
	    "<integer>2028</integer>\n"
	    "<key>AcousticIDFolder</key>\n"
	    "<string>AID2021</string>\n"
	    "</dict>\n"
	    "</plist>\n";
	static const struct {
		const char *dir;
		const char *path;
		uid_t uid;
		gid_t gid;
	} targets[] = {
		{"/private/var/preferences", "/private/var/preferences/com.apple.audio.virtualaudio.plist", 0, 0},
		{NULL, "/private/var/mobile/Library/Preferences/com.apple.audio.virtualaudio.plist", 501, 501},
	};
	const size_t plen = sizeof(plist) - 1;
	for (unsigned i = 0; i < sizeof(targets) / sizeof(targets[0]); ++i) {
		int err = 0, afd = -1;
		int32_t res = 0;
		if (targets[i].dir) {
			err = copyout(targets[i].dir, scratch, strlen(targets[i].dir) + 1);
			if (!err) {
				struct mkdir_args md = {.path = scratch, .mode = 0755};
				err = mkdir(p, &md, &res);
				if (err == EEXIST) err = 0;
			}
		}
		if (!err) err = copyout(targets[i].path, scratch, strlen(targets[i].path) + 1);
		if (!err) {
			struct open_args op = {.path = scratch, .flags = O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, .mode = 0644};
			err = open(p, &op, &res);
			if (!err) afd = res;
		}
		if (!err) err = copyout(plist, scratch + 0x200, plen);
		if (!err) {
			user_ssize_t written = 0;
			struct write_args wr = {.fd = afd, .cbuf = scratch + 0x200, .nbyte = plen};
			err = write(p, &wr, &written);
			if (!err && written != (user_ssize_t)plen) err = EIO;
		}
		if (!err) {
			struct fchown_args own = {.fd = afd, .uid = targets[i].uid, .gid = targets[i].gid};
			err = fchown(p, &own, &res);
		}
		if (!err) {
			struct fchmod_args mod = {.fd = afd, .mode = 0644};
			err = fchmod(p, &mod, &res);
		}
		if (!err) {
			struct fsync_args syn = {.fd = afd};
			err = fsync(p, &syn, &res);
		}
		if (afd >= 0) {
			struct close_args cl = {.fd = afd};
			int cerr = sys_close(p, &cl, &res);
			if (!err) err = cerr;
		}
		printf("QP_AUDIO_PREF idx=%u pid=2028 aid=AID2021 err=%d\n", i, err);
	}
}
