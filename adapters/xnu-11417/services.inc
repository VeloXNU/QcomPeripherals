	/* The project loads its locally signed job dictionary and daemon
	 * through the same read-only addon mechanism as graphics. */
	unsigned wireless = 0;
	if (PE_parse_boot_argn("nt01-wifi", &wireless, sizeof(wireless)) && wireless == 1) {
		static const char xpc[] = "/private/var/ngpu/nt01-wifi/xpc", system_xpc[] = "/System/Library/xpc";
		static const char bin[] = "/private/var/ngpu/nt01-wifi/bin", system_bin[] = "/usr/libexec";
		static volatile int xs, xe, bs, be;
		native_gpu_addon_mount(p, scratch, 0x600, bin, sizeof(bin), system_bin, sizeof(system_bin),
		    "/usr/libexec/launchd_cache_loader", "/usr/libexec/unixnu-wpa_supplicant", &bs, &be);
		if (!be)
			native_gpu_addon_mount(p, scratch, 0x600, xpc, sizeof(xpc), system_xpc, sizeof(system_xpc),
			    "/System/Library/xpc/foreground_user_endpoints.plist", "/System/Library/xpc/launchd.plist", &xs, &xe);
		printf("QW_SERVICE bin=%d/%d xpc=%d/%d\n", bs, be, xs, xe);
	}
	unsigned audio_mode = 0;
	if (PE_parse_boot_argn("audio", &audio_mode, sizeof(audio_mode)) &&
	    (audio_mode == 1 || audio_mode == 5)) {
		static const char audio_src[] = "/private/var/ngpu/audio";
		static const char audio_dst[] = "/System/Library/Audio/Plug-Ins/HAL";
		static volatile int as, ae;
		native_gpu_addon_mount(p, scratch, 0xa00, audio_src, sizeof(audio_src), audio_dst, sizeof(audio_dst),
		    "/System/Library/Audio/Plug-Ins/HAL/BuiltinAudioPlugin.driver",
		    "/System/Library/Audio/Plug-Ins/HAL/QcomAudio.driver/Info.plist", &as, &ae);
		printf("QP_AUDIO_HAL=%d/%d\n", as, ae);
	}
