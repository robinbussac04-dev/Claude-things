import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  ActionRowBuilder,
  ButtonBuilder,
  ButtonStyle,
  EmbedBuilder,
  MessageFlags,
} from 'discord.js';
import { findByUser } from './redemptions.js';
import { requestHwidReset, getPWF } from './pwf.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const FILE = path.join(__dirname, '..', 'data', 'hwid-resets.json');

let cache = null;
const DEFAULT_COOLDOWN_H = 24;

function load() {
  if (cache) return cache;
  try { cache = JSON.parse(fs.readFileSync(FILE, 'utf8')); } catch { cache = { resets: {} }; }
  if (!cache.resets) cache.resets = {};
  return cache;
}
function save() {
  fs.mkdirSync(path.dirname(FILE), { recursive: true });
  const tmp = FILE + '.tmp';
  fs.writeFileSync(tmp, JSON.stringify(cache, null, 2));
  fs.renameSync(tmp, FILE);
}

function maskKey(k) {
  if (!k) return '***';
  if (k.length <= 8) return k[0] + '***' + k[k.length - 1];
  return k.slice(0, 4) + '…' + k.slice(-4);
}

export function buildPanelPayload(cooldownHours = DEFAULT_COOLDOWN_H) {
  const embed = new EmbedBuilder()
    .setTitle('🔁 Reset HWID')
    .setDescription(
      `Clique sur le bouton ci-dessous pour **reset ton HWID** sur toutes tes clés de licence.\n\n` +
      `⏱️ **Limite : 1 reset / ${cooldownHours}h** par compte.\n` +
      `ℹ️ Tu dois avoir **redeem ta clé** sur ce bot au préalable (sinon, utilise le panel Redeem d'abord).`
    )
    .setColor(0x5865f2)
    .setFooter({ text: 'LDF Devs • PWF Auth HWID management' });
  const row = new ActionRowBuilder().addComponents(
    new ButtonBuilder()
      .setCustomId('hwid:reset')
      .setLabel('Reset mon HWID')
      .setEmoji('🔁')
      .setStyle(ButtonStyle.Primary)
  );
  return { embeds: [embed], components: [row] };
}

export async function handleResetButton(interaction, env) {
  const cooldownHours = Number(env.HWID_COOLDOWN_HOURS) || DEFAULT_COOLDOWN_H;
  const cooldownMs = cooldownHours * 60 * 60 * 1000;

  await interaction.deferReply({ flags: MessageFlags.Ephemeral });

  if (!getPWF()) {
    return interaction.editReply({ content: '⚠️ PWF Auth non configuré sur le bot.' });
  }

  const userId = interaction.user.id;
  const keys = findByUser(userId);
  if (!keys.length) {
    return interaction.editReply({
      content: '❌ Tu n\'as aucune clé enregistrée sur ton compte Discord. Utilise d\'abord le panel **Redeem** pour lier ta clé.',
    });
  }

  // Cooldown check
  const data = load();
  const prev = data.resets[userId];
  if (prev?.lastResetAt) {
    const elapsed = Date.now() - new Date(prev.lastResetAt).getTime();
    if (elapsed < cooldownMs) {
      const remaining = cooldownMs - elapsed;
      const nextTs = Math.floor((new Date(prev.lastResetAt).getTime() + cooldownMs) / 1000);
      return interaction.editReply({
        content: `⏱️ Tu as déjà reset ton HWID récemment. Prochain reset possible <t:${nextTs}:R> (<t:${nextTs}:t>).`,
      });
    }
  }

  // Fire a reset for every linked key, using the stored product when available
  const results = [];
  for (const k of keys) {
    try {
      const res = await requestHwidReset(
        k.license_key,
        k.product ?? null,
        `Discord user ${interaction.user.tag} (${userId})`
      );
      const ok = res && (res.success === true || res.status === 'ok' || res.status === 'success' || res.message?.toLowerCase?.().includes('success'));
      results.push({ key: k.license_key, product: k.product_label ?? k.product ?? res?._label ?? res?._product ?? 'default', ok, raw: res });
    } catch (e) {
      results.push({ key: k.license_key, product: k.product_label ?? k.product ?? 'default', ok: false, error: e.message });
    }
  }

  // Record on first OK (so a total failure doesn't start the cooldown)
  const anyOk = results.some((r) => r.ok);
  if (anyOk) {
    data.resets[userId] = {
      lastResetAt: new Date().toISOString(),
      count: (prev?.count ?? 0) + 1,
      username: interaction.user.tag,
    };
    save();
  }

  const lines = results.map((r) => {
    if (r.ok) return `✅ **${r.product}** — \`${maskKey(r.key)}\` reset OK`;
    const detail = r.error || r.raw?.message || r.raw?.error_code || 'échec';
    return `❌ **${r.product}** — \`${maskKey(r.key)}\` — ${detail}`;
  });

  const embed = new EmbedBuilder()
    .setTitle(anyOk ? '🔁 Reset HWID' : '⚠️ Reset HWID — échec')
    .setColor(anyOk ? 0x3ecf8e : 0xe74c3c)
    .setDescription(lines.join('\n'))
    .setFooter({ text: anyOk ? `Prochain reset dispo dans ${cooldownHours}h` : 'Aucun cooldown appliqué, retente plus tard' });

  await interaction.editReply({ embeds: [embed] });

  // Log to admin channel if configured
  if (env.HWID_RESET_LOG_CHANNEL_ID) {
    try {
      const ch = await interaction.client.channels.fetch(env.HWID_RESET_LOG_CHANNEL_ID);
      const logEmbed = new EmbedBuilder()
        .setTitle(anyOk ? '🔁 HWID reset' : '⚠️ HWID reset failed')
        .setColor(anyOk ? 0x3ecf8e : 0xe74c3c)
        .addFields(
          { name: 'User', value: `<@${userId}>\n\`${interaction.user.tag}\``, inline: true },
          { name: 'Clés', value: results.map((r) => `${r.ok ? '✅' : '❌'} \`${maskKey(r.key)}\``).join('\n') || '—' }
        )
        .setTimestamp(new Date());
      await ch.send({ embeds: [logEmbed] });
    } catch {}
  }
}
