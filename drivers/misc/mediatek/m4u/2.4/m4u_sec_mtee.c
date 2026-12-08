// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/mutex.h>
#include <linux/string.h>

#include "m4u_priv.h"
#include "m4u_sec_mtee.h"

#include "tz_cross/trustzone.h"
#include "tz_cross/ta_m4u.h"
#include "trustzone/kree/system.h"

#ifndef M4U_TZCMD_CONFIG_PORT_ARRAY
#define M4U_TZCMD_CONFIG_PORT_ARRAY 65
#endif

static KREE_SESSION_HANDLE m4u_session;
static bool m4u_session_open;
static struct m4u_msg m4u_mtee_msg;
static struct m4u_sec_context m4u_mtee_ctx = {
	.name = "m4u_mtee",
	.m4u_msg = &m4u_mtee_msg,
};
static DEFINE_MUTEX(m4u_mtee_lock);

void m4u_sec_set_context(void)
{
}

int m4u_sec_context_init(void)
{
	int ret;

	if (m4u_session_open)
		return 0;

	ret = KREE_CreateSession(TZ_TA_M4U_UUID, &m4u_session);
	if (ret != TZ_RESULT_SUCCESS) {
		M4UMSG("%s: CreateSession %s failed 0x%x\n", __func__,
		       TZ_TA_M4U_UUID, ret);
		return -EFAULT;
	}

	m4u_session_open = true;
	M4UINFO("%s: session 0x%x\n", __func__, m4u_session);
	return 0;
}

int m4u_sec_context_deinit(void)
{
	if (m4u_session_open)
		KREE_CloseSession(m4u_session);
	m4u_session_open = false;
	return 0;
}

struct m4u_sec_context *m4u_sec_ctx_get(unsigned int cmd)
{
	if (!m4u_session_open) {
		M4UMSG("%s: no session for cmd 0x%x\n", __func__, cmd);
		return NULL;
	}

	mutex_lock(&m4u_mtee_lock);
	memset(&m4u_mtee_msg, 0, sizeof(m4u_mtee_msg));
	return &m4u_mtee_ctx;
}

int m4u_sec_ctx_put(struct m4u_sec_context *ctx)
{
	mutex_unlock(&m4u_mtee_lock);
	return 0;
}

int m4u_exec_cmd(struct m4u_sec_context *ctx)
{
	struct m4u_msg *msg = ctx->m4u_msg;
	union MTEEC_PARAM param[4];
	uint32_t types;
	uint32_t tzcmd;
	int ret;

	memset(param, 0, sizeof(param));

	switch (msg->cmd) {
	case CMD_M4UTL_INIT:
		tzcmd = M4U_TZCMD_SEC_INIT;
		param[0].value.a = (uint32_t)msg->init_param.nonsec_pt_pa;
		param[0].value.b = msg->init_param.l2_en;
		param[1].value.a = 1;
		types = TZ_ParamTypes2(TZPT_VALUE_INPUT, TZPT_VALUE_OUTPUT);
		break;
	case CMD_M4U_CFG_PORT:
		tzcmd = M4U_TZCMD_CONFIG_PORT;
		param[0].value.a = msg->port_param.port;
		param[0].value.b = msg->port_param.virt;
		param[1].value.a = msg->port_param.distance;
		param[1].value.b = msg->port_param.direction;
		types = TZ_ParamTypes2(TZPT_VALUE_INPUT, TZPT_VALUE_INPUT);
		break;
	case CMD_M4U_CFG_PORT_ARRAY:
		tzcmd = M4U_TZCMD_CONFIG_PORT_ARRAY;
		param[0].mem.buffer = msg->port_array_param.m4u_port_array;
		param[0].mem.size =
			sizeof(msg->port_array_param.m4u_port_array);
		types = TZ_ParamTypes1(TZPT_MEM_INPUT);
		break;
	case CMD_M4U_REG_BACKUP:
		tzcmd = M4U_TZCMD_REG_BACKUP;
		types = TZ_ParamTypes1(TZPT_NONE);
		break;
	case CMD_M4U_REG_RESTORE:
		tzcmd = M4U_TZCMD_REG_RESTORE;
		types = TZ_ParamTypes1(TZPT_NONE);
		break;
	case CMD_M4U_LARB_BACKUP:
	case CMD_M4U_LARB_RESTORE:
		/* these commands are not needed */
		msg->rsp = 0;
		return 0;
	default:
		M4UMSG("%s: unsupported cmd 0x%x\n", __func__, msg->cmd);
		return -EINVAL;
	}

	ret = KREE_TeeServiceCall(m4u_session, tzcmd, types, param);
	if (ret != TZ_RESULT_SUCCESS) {
		M4UMSG("%s: cmd 0x%x (tz %u) failed 0x%x\n", __func__,
		       msg->cmd, tzcmd, ret);
		return -EFAULT;
	}

	if (msg->cmd == CMD_M4UTL_INIT)
		M4UMSG("%s: sec init done, pgd 0x%llx, sec size 0x%x\n",
		       __func__, msg->init_param.nonsec_pt_pa,
		       param[1].value.a);

	msg->rsp = 0;
	return 0;
}
