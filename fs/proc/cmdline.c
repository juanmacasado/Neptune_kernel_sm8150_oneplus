// SPDX-License-Identifier: GPL-2.0
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/initrd.h>
#include <linux/moduleparam.h>
#include <linux/of.h>
#include <linux/oneplus/boot_mode.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/string.h>
#ifdef CONFIG_KSU_SUSFS
#include <linux/susfs_def.h>
#endif
#include "internal.h"

static const char *proc_command_line __ro_after_init;

/*
 * The GM1901 bootloader can repeat androidboot.mode, with "normal" or "reboot"
 * next to "charger", and may leave out skip_initramfs. Android init has to see
 * a single charger mode and the first-stage ramdisk to start offline charging.
 * The startup reason dc_charger also occurs on ordinary boots, so ignore it.
 */
static char *__init charger_command_line(void)
{
	char *copy __free(kfree) = NULL;
	char *cursor, *arg, *line, *p;
	bool charger = false, skip = false, want = false;

	if (!of_machine_is_compatible("oneplus,guacamoleb") ||
	    !IS_ENABLED(CONFIG_INITRAMFS_IGNORE_SKIP_FLAG))
		return NULL;
	copy = kstrdup(saved_command_line, GFP_KERNEL);
	if (!copy)
		return NULL;

	cursor = copy;
	while ((arg = strsep(&cursor, " \t")) != NULL) {
		/* Keep the literal independent of boot image flag patches. */
		if (strstarts(arg, "skip_") && !strcmp(arg + 5, "initramfs")) {
			if (skip)
				return NULL;
			skip = true;
		} else if (!strcmp(arg, "want_initramfs")) {
			if (want)
				return NULL;
			want = true;
		} else if (!strcmp(arg, "androidboot.mode=charger") ||
			   !strcmp(arg, "androidboot.startupmode=charger")) {
			charger = true;
		} else if (!strcmp(arg, "androidboot.mode=normal") ||
			   !strcmp(arg, "androidboot.mode=reboot")) {
			continue;
		} else if (strstarts(arg, "androidboot.mode=") ||
			   strstarts(arg, "androidboot.force_normal_boot=") ||
			   strstarts(arg, "androidboot.ftm_mode=ftm_") ||
			   strstarts(arg, "androidboot.fastboot=") ||
			   strstarts(arg, "androidboot.bootmode=") ||
			   (strstarts(arg, "androidboot.recoveryreason=") &&
			    strcmp(arg, "androidboot.recoveryreason=000")) ||
			   (strstarts(arg, "androidboot.startupmode=") &&
			    (strstr(arg, "recovery") || strstr(arg, "fastboot"))) ||
			   !strcmp(arg, "recovery") || !strcmp(arg, "fastboot") ||
			   !strcmp(arg, "fastbootd") || !strcmp(arg, "--") ||
			   strchr(arg, '"')) {
			return NULL;
		}
	}
	if (!charger || (skip && want))
		return NULL;

	line = kasprintf(GFP_KERNEL,
			 "%s androidboot.mode=charger androidboot.force_normal_boot=1",
			 saved_command_line);
	if (!line)
		return NULL;
	/* Blank out the earlier modes and keep the first-stage ramdisk. */
	p = line;
	while (p < line + saved_command_line_len) {
		size_t len = strcspn(p, " \t");

		if (len > strlen("androidboot.mode=") && strstarts(p, "androidboot.mode="))
			memset(p, ' ', len);
		else if (len == 14 && strstarts(p, "skip_") && strstarts(p + 5, "initramfs"))
			memcpy(p, "want", 4);
		p += len + 1;
	}
	pr_info("guacamoleb: explicit charger mode selected\n");
	return line;
}

static const char *__init android_command_line(void)
{
	static const char normal[] __initconst = " androidboot.force_normal_boot=1";
	bool force = IS_ENABLED(CONFIG_PROC_CMDLINE_APPEND_ANDROID_FORCE_NORMAL_BOOT);
	char *line __free(kfree) = NULL;
	char *arg, *name, *value;
	bool found = false;

#ifdef CONFIG_INITRAMFS_IGNORE_SKIP_FLAG
	if (initramfs_uses_android_root())
		return saved_command_line;
#endif
	line = charger_command_line();
	if (line)
		return no_free_ptr(line);
	if (IS_BUILTIN(CONFIG_ONEPLUS_BOOT_MODE) &&
	    get_boot_mode() == MSM_BOOT_MODE__RECOVERY)
		force = false;

	line = kmalloc(saved_command_line_len + sizeof(normal), GFP_KERNEL);
	if (!line)
		return saved_command_line;
	memcpy(line, saved_command_line, saved_command_line_len + 1);

	arg = skip_spaces(line);
	while (*arg) {
		char *next = next_arg(arg, &name, &value);
		bool stop = !value && !strcmp(name, "--");
		/* Keep the literal independent of boot image flag patches. */
		bool skip = !value && parameqn(name, "skip_", 5) &&
			    !strcmp(name + 5, "initramfs");

		if (parameq(name, "androidboot.force_normal_boot") ||
		    (value && !strcmp(value, "recovery") &&
		     (parameq(name, "androidboot.mode") || parameq(name, "oplusboot.mode"))))
			force = false;

		/* next_arg() terminates names, values and quoted arguments. */
		memcpy(arg, saved_command_line + (arg - line), next - arg);
		if (stop)
			break;
		if (skip) {
			found = true;
			if (IS_ENABLED(CONFIG_INITRAMFS_IGNORE_SKIP_FLAG))
				memcpy(name, "want", 4);
		}
		arg = next;
	}

	if (!found)
		return saved_command_line;
	if (force) {
		/* Keep the new kernel parameter before the init argument separator. */
		if (*arg)
			arg--;
		memmove(arg + sizeof(normal) - 1, arg, strlen(arg) + 1);
		memcpy(arg, normal, sizeof(normal) - 1);
	}
	return no_free_ptr(line);
}

static int cmdline_proc_show(struct seq_file *m, void *v)
{
#ifdef CONFIG_KSU_SUSFS_SPOOF_CMDLINE_OR_BOOTCONFIG
	if (!susfs_spoof_cmdline_or_bootconfig(m)) {
		seq_putc(m, '\n');
		return 0;
	}
#endif
	seq_puts(m, proc_command_line);
	seq_putc(m, '\n');
	return 0;
}

static int __init proc_cmdline_init(void)
{
	struct proc_dir_entry *pde;

	proc_command_line = saved_command_line;
	if (IS_ENABLED(CONFIG_INITRAMFS_IGNORE_SKIP_FLAG) ||
	    IS_ENABLED(CONFIG_PROC_CMDLINE_APPEND_ANDROID_FORCE_NORMAL_BOOT))
		proc_command_line = android_command_line();

	pde = proc_create_single("cmdline", 0, NULL, cmdline_proc_show);
	if (!pde) {
		if (proc_command_line != saved_command_line)
			kfree(proc_command_line);
		return -ENOMEM;
	}
	pde_make_permanent(pde);
	pde->size = strlen(proc_command_line) + 1;
	return 0;
}
fs_initcall(proc_cmdline_init);
