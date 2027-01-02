// SPDX-License-Identifier: GPL-2.0-only
#ifdef CONFIG_KSU_SUSFS

/* ksu_su_compat_enabled static key is defined in feature/sucompat.c */
DEFINE_STATIC_KEY_TRUE(ksu_is_init_rc_hook_enabled);
DEFINE_STATIC_KEY_TRUE(ksu_is_input_hook_enabled);

int ksu_handle_faccessat(int *dfd, struct filename **filename, int *mode, int *__unused_flags)
{
	struct filename *fname;

	if (!filename || IS_ERR_OR_NULL(*filename))
		return 0;

	fname = *filename;
	if (unlikely(fname->name[0] == '/' && !strcmp(fname->name, SU_PATH))) {
		struct filename *sh = getname_kernel(SH_PATH);
		if (!IS_ERR(sh)) {
			putname(fname);
			*filename = sh;
		}
	}
	return 0;
}

int ksu_handle_stat(int *dfd, struct filename **filename, int *flags)
{
	struct filename *fname;

	if (!filename || IS_ERR_OR_NULL(*filename))
		return 0;

	fname = *filename;
	if (unlikely(fname->name[0] == '/' && !strcmp(fname->name, SU_PATH))) {
		struct filename *sh = getname_kernel(SH_PATH);
		if (!IS_ERR(sh)) {
			putname(fname);
			*filename = sh;
		}
	}
	return 0;
}

int ksu_handle_execveat_sucompat(int *fd, struct filename **filename_ptr,
				 void *argv, void *envp, int *flags)
{
	struct filename *fname;

	if (!filename_ptr || IS_ERR_OR_NULL(*filename_ptr))
		return 1;

	fname = *filename_ptr;
	if (unlikely(fname->name[0] == '/' && !strcmp(fname->name, SU_PATH))) {
		write_sulog('x');
		if (escape_with_root_profile())
			return 1;
		if (is_path_existing(KSUD_PATH)) {
			struct filename *ksud = getname_kernel(KSUD_PATH);
			if (!IS_ERR(ksud)) {
				putname(fname);
				*filename_ptr = ksud;
				ksu_install_su_fd();
				return 0;
			}
		}
		{
			struct filename *sh = getname_kernel(SH_PATH);
			if (!IS_ERR(sh)) {
				putname(fname);
				*filename_ptr = sh;
				return 0;
			}
		}
	}
	return 1;
}

#ifdef CONFIG_KSU_FEATURE_ADBROOT
void ksu_handle_adb_root_execve(struct filename **filename_ptr, void *envp)
{
	if (!filename_ptr || IS_ERR_OR_NULL(*filename_ptr) || !envp)
		return;

	if (unlikely(current->pid != 1)) {
		struct user_arg_ptr *uenvp = (struct user_arg_ptr *)envp;
		void *fn_name = (void *)(*filename_ptr)->name;
		ksu_adb_root_execve(&fn_name, NULL, (void ***)&uenvp->ptr);
	}
}
#endif

void ksu_handle_vfs_fstat(int fd, loff_t *kstat_size_ptr)
{
	struct file *file;

	if (likely(!READ_ONCE(ksu_vfs_read_hook)))
		return;
	if (current->pid != 1)
		return;
	file = fget(fd);
	if (!file)
		return;
	if (is_init_rc(file) && kstat_size_ptr) {
		if (preemptible())
			set_module_rc_len_vfs();
		*kstat_size_ptr += ksu_rc_len + module_rc_len;
	}
	fput(file);
}

void ksu_handle_sys_read(unsigned int fd)
{
	if (likely(!READ_ONCE(ksu_vfs_read_hook)))
		return;
	ksu_handle_sys_read_fd(fd);
}

int ksu_handle_input_handle_event(unsigned int *type, unsigned int *code, int *value)
{
	if (likely(!READ_ONCE(ksu_input_hook)))
		return 0;
	vol_detector_event(NULL, *type, *code, *value);
	return 0;
}

static bool susfs_is_isolated_uid(uid_t uid)
{
	uid_t appid = uid % 100000;
	return (appid >= 90000 && appid <= 98999) || (appid >= 99000 && appid <= 99999);
}

int ksu_handle_setresuid(uid_t ruid, uid_t euid, uid_t suid)
{
	if (unlikely(susfs_is_current_zygote_domain() || susfs_is_current_zygote_next_domain())) {
		struct cred fake_new;

		if (susfs_is_isolated_uid(ruid)) {
			susfs_set_current_proc_no_su();
			susfs_set_current_proc_umounted();
			if (susfs_is_current_zygote_next_domain())
				susfs_set_current_proc_umounted_for_zygote_next();
			fake_new = *current_cred();
			fake_new.uid = make_kuid(current_user_ns(), ruid);
			ksu_handle_umount(&fake_new, current_cred());
			return 0;
		}
		if (unlikely(is_uid_manager(ruid))) {
			disable_seccomp();
			set_thread_flag(TIF_KSU_MANAGED);
			ksu_install_fd();
			return 0;
		}
		if (ruid % 100000 >= 10000 && ksu_uid_should_umount(ruid)) {
			susfs_set_current_proc_no_su();
			susfs_set_current_proc_umounted();
			if (susfs_is_current_zygote_next_domain())
				susfs_set_current_proc_umounted_for_zygote_next();
			fake_new = *current_cred();
			fake_new.uid = make_kuid(current_user_ns(), ruid);
			ksu_handle_umount(&fake_new, current_cred());
			return 0;
		}
		if (ksu_is_allow_uid_for_current(ruid)) {
			disable_seccomp();
			set_thread_flag(TIF_KSU_MANAGED);
			return 0;
		}
		susfs_set_current_proc_no_su();
	}
	return 0;
}

#endif /* CONFIG_KSU_SUSFS */
