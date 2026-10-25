// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Michael Hsiao <michael.hsiao@mediatek.com>
 */

/*******************************************************************************
 *
 * Filename:
 * ---------
 *   mt_soc_machine.c
 *
 * Project:
 * --------
 *   Audio soc machine driver
 *
 * Description:
 * ------------
 *   Audio machine driver
 *
 * Author:
 * -------
 * Chipeng Chang
 *
 *------------------------------------------------------------------------------
 *
 ******************************************************************************
 */

/*****************************************************************************
 *                     C O M P I L E R   F L A G S
 *****************************************************************************/

/*****************************************************************************
 *                E X T E R N A L   R E F E R E N C E S
 *****************************************************************************/
#include "mtk-auddrv-afe.h"
#include "mtk-auddrv-ana.h"
#include "mtk-auddrv-clk.h"
#include "mtk-auddrv-common.h"
#include "mtk-auddrv-def.h"
#include "mtk-auddrv-kernel.h"
#include "mtk-soc-afe-control.h"

#include <asm/div64.h>
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/sched.h>
#include <linux/semaphore.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <linux/wait.h>
#include <stdarg.h>

#include "mtk-soc-codec-63xx.h"
#include <linux/clk.h>

#include <linux/delay.h>
#include <linux/gpio.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <sound/core.h>
#include <sound/jack.h>
#include <sound/soc.h>
#include <sound/soc-dapm.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/jack.h>
#include "mtk-soc-codec-63xx.h"
#include "mtk-soc-speaker-amp.h"
#include <linux/of_gpio.h>

#include "../../codecs/rt5616-amzn.h"
#include "../../codecs/tlv320adc5140.h"

static const struct of_device_id mt_audio_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8183-soc-athena-card", },
	{ }
};

static struct clk_always_on_priv *athena_data;
static unsigned int default_playback_sample_rate = 48000;
static unsigned int default_recording_sample_rate = 16000;
static unsigned int mclk_frequency;
static unsigned int use_mclk_source_en;

/* always on i2s1 clk from dts config */
int mt_soc_i2s1_clk_always_on(void)
{
	return athena_data ? athena_data->i2s1_clk_always_on : 0;
}
EXPORT_SYMBOL(mt_soc_i2s1_clk_always_on);

/* always on i2s2 clk from dts config */
int mt_soc_i2s2_clk_always_on(void)
{
	return athena_data ? athena_data->i2s2_clk_always_on : 0;
}
EXPORT_SYMBOL(mt_soc_i2s2_clk_always_on);


/* i2s1 bit width from dts config */
int mt_aud_i2s1_bit_width(void)
{
	return athena_data ? athena_data->i2s1_bit_width : 0;
}
EXPORT_SYMBOL(mt_aud_i2s1_bit_width);

/* i2s2 bit width from dts config */
int mt_aud_i2s2_bit_width(void)
{
	return athena_data ? athena_data->i2s2_bit_width : 0;
}
EXPORT_SYMBOL(mt_aud_i2s2_bit_width);

/* i2s1 samplerate from dts config */
int mt_aud_i2s1_samplerate(void)
{
	return athena_data ? athena_data->i2s1_samplerate : 0;
}
EXPORT_SYMBOL(mt_aud_i2s1_samplerate);

/* i2s2 samplerate from dts config */
int mt_aud_i2s2_samplerate(void)
{
	return athena_data ? athena_data->i2s2_samplerate : 0;
}
EXPORT_SYMBOL(mt_aud_i2s2_samplerate);


static struct snd_soc_dai_link_component athena_dac_codecs[] = {
	{
		.dai_name = "tas5805m-amplifier",
	},
};

static int rt5616_hw_params(struct snd_pcm_substream *substream,
			    struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	unsigned int rate = params_rate(params);
	unsigned int freq_in, freq_out = rate * 512;
	int pll_src, ret;

	if (use_mclk_source_en) {
		pll_src = RT5616_PLL1_S_MCLK;
		freq_in = mclk_frequency;
	} else {
		pll_src = RT5616_PLL1_S_BCLK1;
		freq_in = rate * params_width(params) * 2;
	}

	ret = snd_soc_dai_set_pll(codec_dai, 0, pll_src, freq_in, freq_out);
	if (ret < 0) {
		pr_err("%s failed to set pll: %d\n", __func__, ret);
		return ret;
	}

	ret = snd_soc_dai_set_sysclk(codec_dai, RT5616_SCLK_S_PLL1, freq_out,
				     SND_SOC_CLOCK_IN);
	if (ret < 0)
		pr_err("%s failed to set sysclk: %d\n", __func__, ret);

	return ret;
}

static struct snd_soc_ops rt5616_machine_ops = {
	.hw_params = rt5616_hw_params,
};

static int mt_soc_audio_init_rt(struct snd_soc_pcm_runtime *rtd)
{
	snd_soc_dapm_ignore_suspend(&rtd->card->dapm, "HPOL");
	snd_soc_dapm_ignore_suspend(&rtd->card->dapm, "HPOR");
	return 0;
}

static uint32_t capture_cfg;

enum capture_configs {
	CAPTURE_CONFIG_TDM_ADC5140 = 0,
	CAPTURE_CONFIG_SPI_ADC5140,
};

static int tlv5140_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd;
	struct snd_soc_dai *codec_dai;
	int i;

	pr_info("%s\n", __func__);

	if (substream == NULL) {
		pr_err("%s invalid stream parameter\n", __func__);
		return -EINVAL;
	}

	rtd = substream->private_data;
	if (rtd == NULL) {
		pr_err("%s invalid runtime parameter\n", __func__);
		return -EINVAL;
	}

	for (i = 0; i < rtd->num_codecs; i++) {
		codec_dai = rtd->codec_dais[i];
		if (codec_dai == NULL) {
			pr_err("%s invalid dai parameter. i %d\n", __func__, i);
			return -EINVAL;
		}

		if (i == 0 && capture_cfg == CAPTURE_CONFIG_SPI_ADC5140) {
			/* Set MCLK rate in codec */
			snd_soc_dai_set_sysclk(codec_dai, 0,
				ADC5140_FREQ_12288000, SND_SOC_CLOCK_OUT);

			/* In SPI Config, make ADC_A Master */
			snd_soc_dai_set_fmt(codec_dai, SND_SOC_DAIFMT_CBM_CFM |
				SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF);
		} else
			snd_soc_dai_set_fmt(codec_dai, SND_SOC_DAIFMT_CBS_CFS |
				SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF);
	}

	return 0;
}


static struct snd_soc_ops tlv5140_machine_ops = {
	.hw_params = tlv5140_hw_params,
};

static struct snd_soc_dai_link_component tlv320adc5140_codecs[] = {
	{
		.dai_name = "tlv320adc5140-codec-a",
	},
};

/* snd_soc_ops */
static int mt_machine_trigger(struct snd_pcm_substream *substream, int cmd)
{
	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		EnableAfe(true);
		return 0;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		EnableAfe(false);
		return 0;
	}
	return -EINVAL;
}

static struct snd_soc_ops mt_machine_audio_ops = {
	.trigger = mt_machine_trigger,
};

/* Digital audio interface glue - connects codec <---> CPU */
static struct snd_soc_dai_link mt_soc_dai_common[] = {
	/* FrontEnd DAI Links */
	{
		.name = "MultiMedia1",
		.stream_name = MT_SOC_DL1_STREAM_NAME,
		.cpu_dai_name = MT_SOC_DL1DAI_NAME,
		.platform_name = MT_SOC_DL1_PCM,
		.codec_dai_name = MT_SOC_CODEC_TXDAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "MultiMedia2",
		.stream_name = MT_SOC_UL1_STREAM_NAME,
		.cpu_dai_name = MT_SOC_UL1DAI_NAME,
		.platform_name = MT_SOC_UL1_PCM,
		.codec_dai_name = MT_SOC_CODEC_RXDAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "Voice_MD1",
		.stream_name = MT_SOC_VOICE_MD1_STREAM_NAME,
		.cpu_dai_name = MT_SOC_VOICE_MD1_NAME,
		.platform_name = MT_SOC_VOICE_MD1,
		.codec_dai_name = MT_SOC_CODEC_VOICE_MD1DAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
#ifdef CONFIG_MTK_HDMI_TDM
	{
		.name = "HDMI_OUT",
		.stream_name = MT_SOC_HDMI_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_HDMI_NAME,
		.platform_name  = MT_SOC_HDMI_PCM,
		.codec_dai_name = MT_SOC_CODEC_HDMI_DUMMY_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
#endif
	{
		.name = "ULDLOOPBACK",
		.stream_name = MT_SOC_ULDLLOOPBACK_STREAM_NAME,
		.cpu_dai_name = MT_SOC_ULDLLOOPBACK_NAME,
		.platform_name = MT_SOC_ULDLLOOPBACK_PCM,
		.codec_dai_name = MT_SOC_CODEC_ULDLLOOPBACK_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "I2S0OUTPUT",
		.stream_name = MT_SOC_I2S0_STREAM_NAME,
		.cpu_dai_name = MT_SOC_I2S0_NAME,
		.platform_name = MT_SOC_I2S0_PCM,
		.codec_dai_name = MT_SOC_CODEC_I2S0_DUMMY_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "MRGRX",
		.stream_name = MT_SOC_MRGRX_STREAM_NAME,
		.cpu_dai_name = MT_SOC_MRGRX_NAME,
		.platform_name = MT_SOC_MRGRX_PCM,
		.codec_dai_name = MT_SOC_CODEC_MRGRX_DAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "MRGRXCAPTURE",
		.stream_name = MT_SOC_MRGRX_CAPTURE_STREAM_NAME,
		.cpu_dai_name = MT_SOC_MRGRX_NAME,
		.platform_name = MT_SOC_MRGRX_AWB_PCM,
		.codec_dai_name = MT_SOC_CODEC_MRGRX_DUMMY_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "I2S0DL1OUTPUT",
		.stream_name = MT_SOC_I2SDL1_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_I2S0DL1_NAME,
		.platform_name  = MT_SOC_I2S0DL1_PCM,
		.codecs = athena_dac_codecs,
		.num_codecs = 1,
		.dai_fmt = SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF |
			   SND_SOC_DAIFMT_CBS_CFS,
	},
	{
		.name = "DEEP_BUFFER_DL_OUTPUT",
		.stream_name = MT_SOC_DEEP_BUFFER_DL_STREAM_NAME,
		.cpu_dai_name = "snd-soc-dummy-dai",
		.platform_name = MT_SOC_DEEP_BUFFER_DL_PCM,
		.codec_dai_name = MT_SOC_CODEC_DEEPBUFFER_TX_DAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "DL1AWBCAPTURE",
		.stream_name = MT_SOC_DL1_AWB_RECORD_STREAM_NAME,
		.cpu_dai_name = MT_SOC_DL1AWB_NAME,
		.platform_name = MT_SOC_DL1_AWB_PCM,
		.codec_dai_name = MT_SOC_CODEC_DL1AWBDAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "Voice_MD1_BT",
		.stream_name = MT_SOC_VOICE_MD1_BT_STREAM_NAME,
		.cpu_dai_name = MT_SOC_VOICE_MD1_BT_NAME,
		.platform_name = MT_SOC_VOICE_MD1_BT,
		.codec_dai_name = MT_SOC_CODEC_VOICE_MD1_BTDAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "VOIP_CALL_BT_PLAYBACK",
		.stream_name = MT_SOC_VOIP_BT_OUT_STREAM_NAME,
		.cpu_dai_name = MT_SOC_VOIP_CALL_BT_OUT_NAME,
		.platform_name = MT_SOC_VOIP_BT_OUT,
		.codec_dai_name = MT_SOC_CODEC_VOIPCALLBTOUTDAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "VOIP_CALL_BT_CAPTURE",
		.stream_name = MT_SOC_VOIP_BT_IN_STREAM_NAME,
		.cpu_dai_name = MT_SOC_VOIP_CALL_BT_IN_NAME,
		.platform_name = MT_SOC_VOIP_BT_IN,
		.codec_dai_name = MT_SOC_CODEC_VOIPCALLBTINDAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "TDM_Debug_CAPTURE",
		.stream_name = MT_SOC_TDM_CAPTURE_STREAM_NAME,
		.cpu_dai_name = MT_SOC_TDMRX_NAME,
		.platform_name = MT_SOC_TDMRX_PCM,
		.codec_dai_name = MT_SOC_CODEC_TDMRX_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "FM_MRG_TX",
		.stream_name = MT_SOC_FM_MRGTX_STREAM_NAME,
		.cpu_dai_name = MT_SOC_FM_MRGTX_NAME,
		.platform_name = MT_SOC_FM_MRGTX_PCM,
		.codec_dai_name = MT_SOC_CODEC_FMMRGTXDAI_DUMMY_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "MultiMedia3",
		.stream_name = MT_SOC_UL1DATA2_STREAM_NAME,
		.cpu_dai_name = MT_SOC_UL2DAI_NAME,
		.platform_name = MT_SOC_UL2_PCM,
		.codec_dai_name = MT_SOC_CODEC_RXDAI2_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "I2S0_AWB_CAPTURE",
		.stream_name = MT_SOC_I2S0AWB_STREAM_NAME,
		.cpu_dai_name = MT_SOC_I2S0AWBDAI_NAME,
		.platform_name = MT_SOC_I2S0_AWB_PCM,
		.codec_dai_name = MT_SOC_CODEC_I2S0AWB_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "I2S2_ADC_CAPTURE",
		.stream_name = MT_SOC_I2S2ADC2_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_I2S2ADC2DAI_NAME,
		.platform_name  = MT_SOC_I2S2_ADC2_PCM,
		.codecs = tlv320adc5140_codecs,
		.num_codecs = 1,
		.ops = &tlv5140_machine_ops,
	},
	{
		.name = "Voice_MD2",
		.stream_name = MT_SOC_VOICE_MD2_STREAM_NAME,
		.cpu_dai_name = MT_SOC_VOICE_MD2_NAME,
		.platform_name = MT_SOC_VOICE_MD2,
		.codec_dai_name = MT_SOC_CODEC_VOICE_MD2DAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "PLATOFRM_CONTROL",
		.stream_name = MT_SOC_ROUTING_STREAM_NAME,
		.cpu_dai_name = "snd-soc-dummy-dai",
		.platform_name = MT_SOC_ROUTING_PCM,
		.codec_dai_name = MT_SOC_CODEC_DUMMY_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "Voice_MD2_BT",
		.stream_name = MT_SOC_VOICE_MD2_BT_STREAM_NAME,
		.cpu_dai_name = MT_SOC_VOICE_MD2_BT_NAME,
		.platform_name = MT_SOC_VOICE_MD2_BT,
		.codec_dai_name = MT_SOC_CODEC_VOICE_MD2_BTDAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "HP_IMPEDANCE",
		.stream_name = MT_SOC_HP_IMPEDANCE_STREAM_NAME,
		.cpu_dai_name = MT_SOC_HP_IMPEDANCE_NAME,
		.platform_name = MT_SOC_HP_IMPEDANCE_PCM,
		.codec_dai_name = MT_SOC_CODEC_HP_IMPEDANCE_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "FM_I2S_RX_Playback",
		.stream_name = MT_SOC_FM_I2S_PLAYBACK_STREAM_NAME,
		.cpu_dai_name = MT_SOC_FM_I2S_NAME,
		.platform_name = MT_SOC_FM_I2S_PCM,
		.codec_dai_name = MT_SOC_CODEC_FM_I2S_DAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "FM_I2S_RX_Capture",
		.stream_name = MT_SOC_FM_I2S_CAPTURE_STREAM_NAME,
		.cpu_dai_name = MT_SOC_FM_I2S_NAME,
		.platform_name = MT_SOC_FM_I2S_AWB_PCM,
		.codec_dai_name = MT_SOC_CODEC_FM_I2S_DUMMY_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
	{
		.name = "MultiMedia_DL2",
		.stream_name = MT_SOC_DL2_STREAM_NAME,
		.cpu_dai_name = MT_SOC_DL2DAI_NAME,
		.platform_name = MT_SOC_DL2_PCM,
		.codec_dai_name = MT_SOC_CODEC_TXDAI2_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "MultiMedia_DL3",
		.stream_name = MT_SOC_DL3_STREAM_NAME,
		.cpu_dai_name = "snd-soc-dummy-dai",
		.platform_name = "snd-soc-dummy",
		.codec_dai_name = MT_SOC_CODEC_OFFLOAD_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
#ifdef _NON_COMMON_FEATURE_READY
	{
		.name = "MOD_DAI_CAPTURE",
		.stream_name = MT_SOC_MODDAI_STREAM_NAME,
		.cpu_dai_name	= MT_SOC_MOD_DAI_NAME,
		.platform_name	= MT_SOC_MOD_DAI_PCM,
		.codec_dai_name = MT_SOC_CODEC_MOD_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
#endif
#ifdef CONFIG_MTK_AUDIO_TUNNELING_SUPPORT
	{
		.name = "OFFLOAD",
		.stream_name = MT_SOC_OFFLOAD_STREAM_NAME,
		.cpu_dai_name = MT_SOC_OFFLOAD_PLAYBACK_DAI_NAME,
		.platform_name = MT_SOC_PLAYBACK_OFFLOAD,
		.codec_dai_name = MT_SOC_CODEC_OFFLOAD_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
#endif
#ifdef _NON_COMMON_FEATURE_READY
	{
		.name = "PCM_ANC",
		.stream_name = MT_SOC_ANC_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_ANC_NAME,
		.platform_name  = MT_SOC_ANC_PCM,
		.codec_dai_name = MT_SOC_CODEC_ANC_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
#endif
	{
		.name = "ANC_RECORD",
		.stream_name = MT_SOC_ANC_RECORD_STREAM_NAME,
		.cpu_dai_name = MT_SOC_ANC_RECORD_DAI_NAME,
		.platform_name = MT_SOC_I2S2_ADC2_PCM,
		.codec_dai_name = MT_SOC_CODEC_DUMMY_DAI_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
		.ops = &mt_machine_audio_ops,
	},
#ifdef _NON_COMMON_FEATURE_READY
	{
		.name = "Voice_Ultrasound",
		.stream_name = MT_SOC_VOICE_ULTRA_STREAM_NAME,
		.cpu_dai_name	= "snd-soc-dummy-dai",
		.platform_name	= MT_SOC_VOICE_ULTRA,
		.codec_dai_name = MT_SOC_CODEC_VOICE_ULTRADAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
#endif
	{
		.name = "Voice_USB",
		.stream_name = MT_SOC_VOICE_USB_STREAM_NAME,
		.cpu_dai_name = "snd-soc-dummy-dai",
		.platform_name = MT_SOC_VOICE_USB,
		.codec_dai_name = MT_SOC_CODEC_VOICE_USBDAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "Voice_USB_ECHOREF",
		.stream_name = MT_SOC_VOICE_USB_ECHOREF_STREAM_NAME,
		.cpu_dai_name = "snd-soc-dummy-dai",
		.platform_name = MT_SOC_VOICE_USB_ECHOREF,
		.codec_dai_name = MT_SOC_CODEC_VOICE_USB_ECHOREF_DAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
		.playback_only = true,
	},
	{
		.name = "Ap_Dmic_Capture",
		.stream_name = MT_SOC_AP_DMIC_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_AP_DMIC_DAI_NAME,
		.platform_name  = MT_SOC_AP_DMIC_PCM,
		.codec_dai_name = MT_SOC_CODEC_RXDAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "I2S3DL3OUTPUT",
		.stream_name = MT_SOC_I2S3_DL3_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_I2S3DL3_NAME,
		.platform_name  = MT_SOC_I2S3_DL3_PCM,
		.codec_dai_name = "snd-soc-dummy-dai",
		.codec_name = "snd-soc-dummy",
	},
	{
		.name = "I2S0VUL2CAPTURE",
		.stream_name = MT_SOC_I2S0VUL2_CAPTURE_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_I2S0VUL2_NAME,
		.platform_name  = MT_SOC_I2S0_VUL2_PCM,
		.codec_dai_name = "snd-soc-dummy-dai",
		.codec_name = "snd-soc-dummy",
	},
#ifdef CONFIG_MTK_AUDIO_SCP_SPKPROTECT_SUPPORT
	{
		.name = "DL1SCPSPKOUTPUT",
		.stream_name = MT_SOC_DL1SCPSPK_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_DL1SCPSPK_NAME,
		.platform_name  = MT_SOC_DL1SCPSPK_PCM,
		.codec_dai_name = MT_SOC_CODEC_SPKSCPTXDAI_NAME,
		.codec_name = MT_SOC_CODEC_NAME,
	},
	{
		.name = "VOICE_SCP",
		.stream_name = MT_SOC_SCPVOICE_STREAM_NAME,
		.cpu_dai_name   = MT_SOC_SCPVOICE_NAME,
		.platform_name  = MT_SOC_SCP_VOICE_PCM,
		.codec_dai_name = "snd-soc-dummy-dai",
		.codec_name = "snd-soc-dummy",
	},
#endif
#ifdef CONFIG_MTK_VOW_BARGE_IN_SUPPORT
	{
		.name = "VOW_BARGE_IN",
		.stream_name = MT_SOC_VOW_BARGE_IN_STREAM_NAME,
		.cpu_dai_name = MT_SOC_VOW_BARGE_IN_NAME,
		.platform_name = MT_SOC_VOW_BARGE_IN_PCM,
		.codec_dai_name = MT_SOC_CODEC_VOW_BARGE_IN_NAME,
		.codec_name = MT_SOC_CODEC_DUMMY_NAME,
	},
#endif
};

static struct snd_soc_dai_link mt_soc_dai_component[
	ARRAY_SIZE(mt_soc_dai_common)];

static struct snd_soc_card mt_snd_soc_card_mt = {
	.name = "mt-snd-card",
	.dai_link = mt_soc_dai_common,
	.num_links = ARRAY_SIZE(mt_soc_dai_common),
};

static int mt_soc_snd_init(struct platform_device *pdev)
{
	struct snd_soc_card *card = &mt_snd_soc_card_mt;
	struct device_node *node = NULL;
	struct device_node *codec_node;
	struct snd_soc_dai_link *dl1_link = NULL;
	int ret;
	int i;

	athena_data = devm_kzalloc(&pdev->dev, sizeof(*athena_data), GFP_KERNEL);
	if (!athena_data)
		return -ENOMEM;

	/* for TI ADC*/
	capture_cfg = CAPTURE_CONFIG_TDM_ADC5140;

	for (i = 0; i < ARRAY_SIZE(mt_soc_dai_common); i++) {
		if (mt_soc_dai_common[i].codecs == athena_dac_codecs)
			dl1_link = &mt_soc_dai_common[i];
	}

	codec_node = of_find_compatible_node(NULL, NULL, "realtek,rt5616-amzn");
	if (codec_node && of_device_is_available(codec_node) && dl1_link) {
		pr_info("%s: using rt5616 for I2S0DL1\n", __func__);
		athena_dac_codecs[0].of_node = codec_node;
		athena_dac_codecs[0].dai_name = "rt5616-aif1";
		dl1_link->ops = &rt5616_machine_ops;
		dl1_link->init = mt_soc_audio_init_rt;
	} else {
		of_node_put(codec_node);
		athena_dac_codecs[0].of_node =
			of_find_compatible_node(NULL, NULL, "ti,tas5805m");
	}

	tlv320adc5140_codecs[0].of_node =
		of_find_compatible_node(NULL, NULL, "ti,tlv320adc5140");

	node = of_find_matching_node(node, mt_audio_driver_dt_match);
	if (node) {
		if (of_property_read_u32(node, "mclk-frequency", &mclk_frequency))
			mclk_frequency = 0;
		if (of_property_read_u32(node, "use_mclk_source_en", &use_mclk_source_en))
			use_mclk_source_en = 0;

		/* i2s1 clk always on */
		if (of_property_read_u32(node, "mediatek,audio-always-i2s1-clk-on",
							&athena_data->i2s1_clk_always_on)) {
			pr_warn("%s: No always-on-clk type defined\n", __func__);
			athena_data->i2s1_clk_always_on = 0;
		} else {
			pr_warn("%s: set i2s1_clk_always_on = %d\n", __func__, athena_data->i2s1_clk_always_on);
		}

		/* i2s2 clk always on */
		if (of_property_read_u32(node, "mediatek,audio-always-i2s2-clk-on",
									&athena_data->i2s2_clk_always_on)) {
			pr_warn("%s: No always-on-clk type defined\n", __func__);
			athena_data->i2s2_clk_always_on = 0;
		} else {
			pr_warn("%s: set i2s2_clk_always_on = %d\n", __func__, athena_data->i2s2_clk_always_on);
		}

		/* i2s1 bit width */
		if (of_property_read_u32(node, "mediatek,audio-i2s1-bit-width",
							&athena_data->i2s1_bit_width)) {
			pr_warn("%s: No audio-i2s1-bit-width defined\n", __func__);
			athena_data->i2s1_bit_width = 0;
		} else {
			pr_warn("%s: set i2s1_bit_width = %d \n", __func__ , athena_data->i2s1_bit_width);
		}

		/* i2s2 bit width */
		if (of_property_read_u32(node, "mediatek,audio-i2s2-bit-width",
									&athena_data->i2s2_bit_width)) {
			pr_warn("%s: No audio-i2s2-bit-width defined\n", __func__);
			athena_data->i2s2_bit_width = 0;
		} else {
			pr_warn("%s: set i2s2_bit_width = %d \n", __func__ , athena_data->i2s2_bit_width);
		}

		/* i2s1 samplerate */
		if (of_property_read_u32(node, "mediatek,audio-i2s1-samplerate",
								&athena_data->i2s1_samplerate)) {
			pr_warn("%s: No audio-i2s1-samplerate defined using default %d\n",
							__func__, default_playback_sample_rate);
			athena_data->i2s1_samplerate = default_playback_sample_rate;
		} else {
			pr_warn("%s: set i2s1_samplerate = %d \n", __func__ , athena_data->i2s1_samplerate);
		}

		/* i2s2 samplerate */
		if (of_property_read_u32(node, "mediatek,audio-i2s2-samplerate",
							&athena_data->i2s2_samplerate)) {
			pr_warn("%s: No audio-i2s2-samplerate defined using default %d\n",
							__func__, default_recording_sample_rate);
			athena_data->i2s2_samplerate = default_recording_sample_rate;
		} else {
			pr_warn("%s: set i2s2_samplerate = %d \n", __func__ , athena_data->i2s2_samplerate);
		}
	}

	memcpy(mt_soc_dai_component, mt_soc_dai_common, sizeof(mt_soc_dai_common));
	mt_snd_soc_card_mt.dai_link = mt_soc_dai_component;
	mt_snd_soc_card_mt.num_links = ARRAY_SIZE(mt_soc_dai_common);

	card->dev = &pdev->dev;
	platform_set_drvdata(pdev, card);

	ret = devm_snd_soc_register_card(&pdev->dev, card);
	if (ret)
		dev_err(&pdev->dev, "%s snd_soc_register_card fail %d\n",
			__func__, ret);

	return ret;
}

MODULE_DEVICE_TABLE(of, mt_audio_driver_dt_match);

static struct platform_driver mt_audio_driver = {
	.driver = {
		   .name = "mt8183-soc-athena-card",
		   .of_match_table = mt_audio_driver_dt_match,
	},
	.probe = mt_soc_snd_init,
};

module_platform_driver(mt_audio_driver);

/* Module information */
MODULE_AUTHOR("ChiPeng <chipeng.chang@mediatek.com>");
MODULE_DESCRIPTION("ALSA SoC driver ");
MODULE_LICENSE("GPL");
