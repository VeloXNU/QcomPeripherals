/* Separate counters keep a restarting service from consuming the other sample. */
	static _Atomic uint32_t bt_exits, tool_exits;
	if (current_proc() == p &&
	    ((!strcmp(p->p_name, "bluetoothd") && os_atomic_inc_orig(&bt_exits, relaxed) < 2) ||
	    ((!strcmp(p->p_name, "BlueTool") || !strcmp(p->p_name, "QcomBlueTool")) && os_atomic_inc_orig(&tool_exits, relaxed) < 2))) {
		extern void sheng_dump_user_backtrace(const char *tag);
		printf("QW_BT exit %s[%d] status=0x%x\n", p->p_name, proc_getpid(p), rv);
		sheng_dump_user_backtrace(p->p_name);
	}
