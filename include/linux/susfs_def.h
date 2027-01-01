#ifndef KSU_SUSFS_DEF_H
#define KSU_SUSFS_DEF_H

#include <linux/bits.h>
#include <linux/bitops.h>
#include <linux/cred.h>
#include <linux/fs.h>
#include <linux/jump_label.h>
#include <linux/srcu.h>
#include <linux/string.h>

/********/
/* ENUM */
/********/
/* shared with userspace ksu_susfs tool */
#define SUSFS_MAGIC 0xFAFAFAFA
#define CMD_SUSFS_ADD_SUS_PATH 0x55550
#define CMD_SUSFS_SET_ANDROID_DATA_ROOT_PATH 0x55551 /* deprecated */
#define CMD_SUSFS_SET_SDCARD_ROOT_PATH 0x55552 /* deprecated */
#define CMD_SUSFS_ADD_SUS_PATH_LOOP 0x55553
#define CMD_SUSFS_SET_SUS_PATH_UID_FILTER 0x55554
#define CMD_SUSFS_ADD_SUS_MOUNT 0x55560 /* deprecated */
#define CMD_SUSFS_HIDE_SUS_MNTS_FOR_NON_SU_PROCS 0x55561
#define CMD_SUSFS_UMOUNT_FOR_ZYGOTE_ISO_SERVICE 0x55562 /* deprecated */
#define CMD_SUSFS_ADD_SUS_KSTAT 0x55570
#define CMD_SUSFS_UPDATE_SUS_KSTAT 0x55571
#define CMD_SUSFS_ADD_SUS_KSTAT_STATICALLY 0x55572
#define CMD_SUSFS_ADD_TRY_UMOUNT 0x55580 /* deprecated */
#define CMD_SUSFS_SET_UNAME 0x55590
#define CMD_SUSFS_ENABLE_LOG 0x555a0
#define CMD_SUSFS_SET_CMDLINE_OR_BOOTCONFIG 0x555b0
#define CMD_SUSFS_ADD_OPEN_REDIRECT 0x555c0
#define CMD_SUSFS_SHOW_VERSION 0x555e1
#define CMD_SUSFS_SHOW_ENABLED_FEATURES 0x555e2
#define CMD_SUSFS_SHOW_VARIANT 0x555e3
#define CMD_SUSFS_SHOW_SUS_SU_WORKING_MODE 0x555e4 /* deprecated */
#define CMD_SUSFS_IS_SUS_SU_READY 0x555f0 /* deprecated */
#define CMD_SUSFS_SUS_SU 0x60000 /* deprecated */
#define CMD_SUSFS_ENABLE_AVC_LOG_SPOOFING 0x60010
#define CMD_SUSFS_ADD_SUS_MAP 0x60020
#define CMD_SUSFS_SET_PRIORITY_UID_FILTER 0x60030
#define CMD_SUSFS_ADD_SUS_MEMFD 0x60090

#define SUSFS_MAX_LEN_PATHNAME 256 // 256 should address many paths already unless you are doing some strange experimental stuff, then set your own desired length
#define SUSFS_FAKE_CMDLINE_OR_BOOTCONFIG_SIZE 8192 // 8192 is enough I guess
#define SUSFS_ENABLED_FEATURES_SIZE 8192 // 8192 is enough I guess
#define SUSFS_MAX_VERSION_BUFSIZE 16
#define SUSFS_MAX_VARIANT_BUFSIZE 16

/* app package name lists and the uid filters built from them */
#define SUSFS_APP_STR_BUF_SIZE 65535
/* Only the uids within the app uid range (10000 - 19999) are supported. */
#define SUSFS_UID_FILTER_MIN_UID 10000
#define SUSFS_UID_FILTER_MAX_UID 19999
#define SUSFS_UID_FILTER_UID_NUM (SUSFS_UID_FILTER_MAX_UID - SUSFS_UID_FILTER_MIN_UID + 1)
#define SUSFS_UID_FILTER_BITMAP_LEN BITS_TO_LONGS(SUSFS_UID_FILTER_UID_NUM)

#define SUSFS_FAKE_NAME "..5.u.S" /* looked up instead of a sus path, no file may have this name */

#define TRY_UMOUNT_DEFAULT 0 /* used by susfs_try_umount() */
#define TRY_UMOUNT_DETACH 1 /* used by susfs_try_umount() */

#define DEFAULT_KSU_MNT_ID 2000000000 /* used for mounts created or single cloned by ksu process */
#define DEFAULT_KSU_MNT_ID_UNIQUE (1ULL << 62) /* mnt_id_unique of the sus mounts, leaves no gap in the regular ones */
#define DEFAULT_KSU_MNT_GROUP_ID 200000 /* used by mount->mnt_group_id */

/*
 * inode->i_data.flags => A 'unsigned long' type storing flag 'AS_FLAGS_', bit 1 to 31 is not usable since 6.12
 * nd->state => storing flag 'ND_STATE_'
 * lookup flags => storing flag 'ND_FLAGS_', the bit has to be unused by 'LOOKUP_' in linux/namei.h
 * task_struct->thread_info.flags => storing flag 'TIF_'
 */
 // thread_info->flags is unsigned long :D
#define TIF_PROC_UMOUNTED 33
#define TIF_PROC_NO_SU 34
#define TIF_PROC_UMOUNTED_FOR_ZYGOTE_NEXT 35
/* 62 and 63 are taken by the KernelSU driver */

#define AS_FLAGS_SUS_PATH 33
#define AS_FLAGS_SUS_MOUNT 34
#define AS_FLAGS_SUS_KSTAT 35
#define AS_FLAGS_OPEN_REDIRECT 36
#define AS_FLAGS_ANDROID_DATA_ROOT_DIR 37
#define AS_FLAGS_SDCARD_ROOT_DIR 38
#define AS_FLAGS_SUS_MAP 39
#define BIT_SUS_PATH BIT(33)
#define BIT_SUS_MOUNT BIT(34)
#define BIT_SUS_KSTAT BIT(35)
#define BIT_OPEN_REDIRECT BIT(36)
#define BIT_ANDROID_DATA_ROOT_DIR BIT(37)
#define BIT_ANDROID_SDCARD_ROOT_DIR BIT(38)
#define BIT_SUS_MAPS BIT(39)

#define ND_STATE_LOOKUP_LAST 32
#define ND_STATE_OPEN_LAST 64
#define ND_STATE_LAST_SDCARD_SUS_PATH 128
#define ND_FLAGS_LOOKUP_LAST BIT(29)

#define MAGIC_MOUNT_WORKDIR "/debug_ramdisk/workdir"
#define DEFAULT_KSU_MNT_MINOR_DEV (1 << 12) /* should be way enough, here minor(dev) begins with 4097 */

#ifndef FUSE_SUPER_MAGIC
#define FUSE_SUPER_MAGIC 0x65735546
#endif

static inline bool susfs_is_current_app_uid(void) {
	return ((current_uid().val % 100000) >= 10000);
}

static inline bool susfs_is_current_proc_umounted(void) {
	return test_ti_thread_flag(&current->thread_info, TIF_PROC_UMOUNTED);
}

static inline void susfs_set_current_proc_umounted(void) {
	set_ti_thread_flag(&current->thread_info, TIF_PROC_UMOUNTED);
}

static inline bool susfs_is_current_proc_umounted_app(void) {
	return (test_ti_thread_flag(&current->thread_info, TIF_PROC_UMOUNTED) &&
			current_uid().val >= 10000);
}

static inline bool susfs_is_current_proc_umounted_for_zygote_next(void) {
	return test_ti_thread_flag(&current->thread_info, TIF_PROC_UMOUNTED_FOR_ZYGOTE_NEXT);
}

static inline void susfs_set_current_proc_umounted_for_zygote_next(void) {
	set_ti_thread_flag(&current->thread_info, TIF_PROC_UMOUNTED_FOR_ZYGOTE_NEXT);
}

/* processes that can never get root skip all the su checks */
static inline bool susfs_is_current_proc_no_su(void) {
	return test_ti_thread_flag(&current->thread_info, TIF_PROC_NO_SU);
}

static inline void susfs_set_current_proc_no_su(void) {
	set_ti_thread_flag(&current->thread_info, TIF_PROC_NO_SU);
}

static inline bool susfs_starts_with(const char *str, const char *prefix) {
	return str_has_prefix(str, prefix);
}

static inline bool susfs_ends_with(const char *str, const char *suffix) {
	size_t str_len, suffix_len;

	if (!str || !suffix)
		return false;

	str_len = strlen(str);
	suffix_len = strlen(suffix);
	return suffix_len <= str_len && !strcmp(str + str_len - suffix_len, suffix);
}

#define SUSFS_IS_INODE_SUS_MAP(inode) \
		((inode) && \
		unlikely(test_bit(AS_FLAGS_SUS_MAP, &(inode)->i_data.flags)) && \
		susfs_is_current_proc_umounted_app())

#define SUSFS_IS_VMA_SUS_MAP(vma) \
		((vma)->vm_file && \
		SUSFS_IS_INODE_SUS_MAP(file_user_inode((vma)->vm_file)))

#define SUSFS_IS_INODE_OPEN_REDIRECT_WITHOUT_UID_CHECK(inode) \
		((inode) && \
		unlikely(test_bit(AS_FLAGS_OPEN_REDIRECT, &(inode)->i_data.flags)))

#define SUSFS_IS_INODE_OPEN_REDIRECT(inode) \
		(SUSFS_IS_INODE_OPEN_REDIRECT_WITHOUT_UID_CHECK(inode) && \
		susfs_is_current_proc_umounted_app())

/*********/
/* HOOKS */
/*********/
struct kstatfs;
struct seq_file;
struct new_utsname;
struct page;
struct selinux_policy;
struct user_arg_ptr;

DECLARE_STATIC_KEY_FALSE(susfs_is_avc_log_spoofing_enabled);

/*
 * Implemented by the KernelSU driver. Its files include this one as well, so
 * that the compiler compares both sides: a mismatch would link without a
 * complaint and only fail on the device.
 */
DECLARE_STATIC_KEY_TRUE(ksu_su_compat_enabled);
DECLARE_STATIC_KEY_TRUE(ksu_is_init_rc_hook_enabled);
DECLARE_STATIC_KEY_TRUE(ksu_is_input_hook_enabled);
DECLARE_STATIC_KEY_FALSE(fake_status_initialize_key);
extern u32 susfs_ksu_sid;
extern bool ksu_selinux_hide_running;
extern struct page *fake_status;
extern struct selinux_policy *backup_sepolicy;

bool susfs_is_current_ksu_domain(void);
bool __ksu_is_allow_uid_for_current(uid_t uid);
int ksu_handle_execveat(int *fd, struct filename **filename_ptr, void *argv,
			void *envp, int *flags);
int ksu_handle_execveat_sucompat(int *fd, struct filename **filename_ptr,
				 void *argv, void *envp, int *flags);
int ksu_handle_execveat_ksud(int *fd, struct filename **filename_ptr,
			     struct user_arg_ptr *argv,
			     struct user_arg_ptr *envp, int *flags);
int ksu_handle_post_execveat_sucompat(int *fd, struct filename **filename_ptr,
				      void *argv, void *envp, int *flags,
				      int *retval);
int ksu_handle_faccessat(int *dfd, struct filename **filename, int *mode,
			 int *flags);
int ksu_handle_stat(int *dfd, struct filename **filename, int *flags);
void ksu_handle_sys_read(unsigned int fd, char __user **buf_ptr,
			 size_t *count_ptr);
void ksu_handle_vfs_fstat(int fd, loff_t *kstat_size_ptr);
int ksu_handle_input_handle_event(unsigned int *type, unsigned int *code,
				  int *value);
int ksu_handle_setresuid(uid_t ruid, uid_t euid, uid_t suid);
int ksu_handle_sys_reboot(int magic1, int magic2, unsigned int cmd,
			  void __user **arg);
int ksu_handle_slow_avc_audit(u32 *tsid);
void initialize_fake_status(void);
ssize_t my_write_context(struct file *file, char *buf, size_t size);
ssize_t my_write_access(struct file *file, char *buf, size_t size);
int my_setprocattr(const char *name, void *value, size_t size);
int security_context_to_sid_with_policy(struct selinux_policy *policy,
					const char *scontext, u32 scontext_len,
					u32 *sid, u32 def_sid, gfp_t gfp_flags);

/* may the current process use su, that is, see /system/bin/su? */
static inline bool susfs_is_su_visible_for_current(void) {
	return !susfs_is_current_proc_no_su() &&
	       static_branch_likely(&ksu_su_compat_enabled) &&
	       __ksu_is_allow_uid_for_current(current_uid().val);
}

/* apps get the answers of the original SELinux policy */
static inline bool susfs_is_selinux_hidden_for_current(void) {
	return current_uid().val >= 10000 && READ_ONCE(ksu_selinux_hide_running);
}

#ifdef CONFIG_KSU_SUSFS_SUS_PATH
bool susfs_is_inode_sus_path(struct inode *inode);
bool susfs_is_dentry_sus_path(struct dentry *dentry);
bool susfs_is_ino_sus_path(struct super_block *sb, u64 ino);
#endif

#ifdef CONFIG_KSU_SUSFS_SUS_MOUNT
DECLARE_STATIC_KEY_FALSE(susfs_is_hide_sus_mnts_for_non_su_procs_enabled);
bool susfs_is_ksu_mounting(void);
#endif

#ifdef CONFIG_KSU_SUSFS_SUS_KSTAT
bool susfs_is_inode_sus_kstat(struct inode *inode, bool *out_is_fuse);
void susfs_generic_fillattr_spoofer(struct inode *inode, struct kstat *stat);
void susfs_show_map_vma_spoofer(const struct inode *inode, dev_t *out_dev, u64 *out_ino);
int susfs_sus_kstat_spoof_vfs_statfs(struct inode *inode, struct kstatfs *buf);
int statfs_by_dentry_wrapper(struct dentry *dentry, struct kstatfs *buf);
int calculate_f_flags_wrapper(struct vfsmount *mnt);
void susfs_sus_kstat_spoof_inotify_fdinfo(u64 *out_target_ino, dev_t *out_target_dev);
void susfs_sus_kstat_spoof_proc_fd_seq_show(struct inode *inode, int *out_mnt_id, u64 *out_ino);
#endif

#ifdef CONFIG_KSU_SUSFS_SPOOF_UNAME
DECLARE_STATIC_KEY_FALSE(susfs_is_uname_spoof_buffer_set);
void susfs_spoof_uname(struct new_utsname *tmp);
#endif

#ifdef CONFIG_KSU_SUSFS_SPOOF_CMDLINE_OR_BOOTCONFIG
int susfs_spoof_cmdline_or_bootconfig(struct seq_file *m);
#endif

#ifdef CONFIG_KSU_SUSFS_OPEN_REDIRECT
struct filename *susfs_open_redirect_spoof_do_sys_openat(struct inode *inode);
int susfs_open_redirect_spoof_vfs_readlink(struct inode *inode, char __user *buffer, int buflen);
int susfs_open_redirect_get_name(const struct inode *inode, char *buf, size_t size);
void susfs_open_redirect_spoof_show_map_vma(const struct inode *inode, dev_t *out_dev, u64 *out_ino);
#endif

#ifdef CONFIG_KSU_SUSFS_SUS_MEMFD
int susfs_sus_memfd(const char *memfd_name);
#endif

#ifdef CONFIG_KSU_SUSFS_PRIORITY_UID_FILTER
bool susfs_is_priority_uid_filtered(kuid_t uid);
#endif

#endif // #ifndef KSU_SUSFS_DEF_H
