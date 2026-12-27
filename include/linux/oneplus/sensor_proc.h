/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_ONEPLUS_SENSOR_PROC_H
#define _LINUX_ONEPLUS_SENSOR_PROC_H

struct proc_dir_entry;

#if defined(CONFIG_ONEPLUS_PROJECT_INFO) && defined(CONFIG_PROC_FS)
struct proc_dir_entry *oneplus_sensor_proc_dir(void);
#else
static inline struct proc_dir_entry *oneplus_sensor_proc_dir(void)
{
	return NULL;
}
#endif

#endif /* _LINUX_ONEPLUS_SENSOR_PROC_H */
