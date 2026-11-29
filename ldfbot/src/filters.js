// Anti-spam + scam filter + auto-reply "salut" + banned words
// All plug into messageCreate; separated for clarity but kept in one file.

import { EmbedBuilder } from 'discord.js';
import { record as auditRecord } from './audit.js';
import { isTicketChannel, getTicketInfo } from './tickets.js';

const SPAM_WINDOW_MS = 10 * 1000; // 10s window
const SPAM_DUP_LIMIT = 4;         // 4 identical messages in window -> action
const SPAM_BURST_LIMIT = 7;       // 7 total messages in window -> action
const TIMEOUT_MS = 10 * 60 * 1000; // 10 min

const userBuffers = new Map(); // userId -> [{ content, ts }]

function pushMsg(userId, content) {
  const now = Date.now();
  const arr = userBuffers.get(userId) || [];
  arr.push({ content, ts: now });
  const filtered = arr.filter((m) => now - m.ts < SPAM_WINDOW_MS);
  userBuffers.set(userId, filtered);
  return filtered;
}

/* ---------- Banned words (silent timeout + log) ---------- */
const BANNED_TIMEOUT_MS = 10 * 60 * 1000;

// SILENT list: timeout + delete + log only (no channel reply)
const SILENT_WORDS = [
  'vibecode',
];

// INSULT list: timeout + delete + PUBLIC channel announce + log
const INSULT_WORDS = [
  'pute', 'putes', 'putain', 'putains',
  'salope', 'salopes', 'catin',
  'encule', 'enculé', 'enculée', 'enculer', 'enculés', 'enculees', 'enculées',
  'connard', 'connasse', 'conasse', 'connards', 'connasses',
  'batard', 'bâtard', 'batards', 'bâtards',
  'fdp', 'ntm', 'tnm', 'niquetamere', 'niktamere', 'niquetamère',
  'tapette', 'tapettes',
  'pédale', 'pedale',
  'bougnoule', 'bougnoules', 'bamboula',
  'négro', 'negro', 'nègre', 'negre',
  'pédé', 'pede', 'pd',
  'chienne',
];

// Word-boundary safe including common French accented letters
const WORD_CHARS = 'a-zA-Z0-9àâäéèêëïîôöùûüçñÀÂÄÉÈÊËÏÎÔÖÙÛÜÇÑ';

// FR acronym: ia / IA / Ia / iA (standalone)
const AI_ACRONYM_FR = new RegExp(`(?<![${WORD_CHARS}])ia(?![${WORD_CHARS}])`, 'i');
// EN acronym: ai / AI / Ai / aI (standalone) — exclude after apostrophe so "j'ai", "qu'ai", "n'ai" don't trigger
const AI_ACRONYM_EN = new RegExp(`(?<![${WORD_CHARS}'’])ai(?![${WORD_CHARS}])`, 'i');
// Dotted form: a.i / A.I. / a.i.
const AI_DOTTED = /(?<![a-zA-Z0-9])a\.i\.?/i;

const BANNED_PHRASES = [
  // FR
  'intelligence artificielle',
  'intelligences artificielles',
  // EN
  'artificial intelligence',
  'artificial intelligences',
];

function escRx(s) {
  return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

function matchBanned(content) {
  // Silent category first (AI-related + custom)
  if (AI_ACRONYM_FR.test(content)) return { word: 'IA', category: 'silent' };
  if (AI_ACRONYM_EN.test(content)) return { word: 'AI', category: 'silent' };
  if (AI_DOTTED.test(content)) return { word: 'A.I.', category: 'silent' };
  for (const p of BANNED_PHRASES) {
    const rx = new RegExp(`(?<![${WORD_CHARS}])${escRx(p)}(?![${WORD_CHARS}])`, 'i');
    if (rx.test(content)) return { word: p, category: 'silent' };
  }
  for (const w of SILENT_WORDS) {
    const rx = new RegExp(`(?<![${WORD_CHARS}])${escRx(w)}(?![${WORD_CHARS}])`, 'i');
    if (rx.test(content)) return { word: w, category: 'silent' };
  }
  // Insults — public call-out
  for (const w of INSULT_WORDS) {
    const rx = new RegExp(`(?<![${WORD_CHARS}])${escRx(w)}(?![${WORD_CHARS}])`, 'i');
    if (rx.test(content)) return { word: w, category: 'insult' };
  }
  return null;
}

async function checkBannedWords(msg, env) {
  const content = msg.content ?? '';
  const match = matchBanned(content);
  if (!match) return false;
  const { word, category } = match;
  // Delete the message
  try { await msg.delete(); } catch {}
  // Timeout 10 min
  try {
    const member = await msg.guild.members.fetch(msg.author.id);
    await member.timeout(
      BANNED_TIMEOUT_MS,
      category === 'insult' ? `Insulte: ${word}` : `Mot interdit: ${word}`
    );
  } catch (e) {
    console.warn('[filters] banned word timeout failed:', e.message);
  }
  // Public channel call-out for insults only
  if (category === 'insult') {
    try {
      await msg.channel.send({
        content: `🔇 <@${msg.author.id}> a été **timeout 10 minutes pour insulte**.`,
        allowedMentions: { users: [msg.author.id] },
      });
    } catch (e) {
      console.warn('[filters] public call-out send failed:', e.message);
    }
  }
  // Audit (always)
  auditRecord('word_ban', {
    user: { id: msg.author.id, tag: msg.author.tag },
    channelId: msg.channel.id,
    channelName: msg.channel.name,
    word,
    category,
    content: content.slice(0, 500),
  });
  // Mod log channel (if configured)
  if (env.MOD_LOG_CHANNEL_ID) {
    try {
      const ch = await msg.client.channels.fetch(env.MOD_LOG_CHANNEL_ID);
      const safe = content.slice(0, 900).replace(/```/g, '`‌``');
      const title = category === 'insult'
        ? '🤬 Timeout — insulte'
        : '🔇 Timeout silencieux — mot interdit';
      const color = category === 'insult' ? 0xff4d4d : 0xe74c3c;
      const embed = new EmbedBuilder()
        .setTitle(title)
        .setColor(color)
        .addFields(
          { name: 'User', value: `<@${msg.author.id}>\n\`${msg.author.tag}\``, inline: true },
          { name: 'Mot déclencheur', value: `\`${word}\``, inline: true },
          { name: 'Catégorie', value: category, inline: true },
          { name: 'Salon', value: `<#${msg.channel.id}>`, inline: true },
          { name: 'Message', value: '```' + safe + '```' },
          { name: 'Durée', value: '10 minutes', inline: true },
        )
        .setTimestamp(new Date());
      await ch.send({ embeds: [embed] });
    } catch (e) {
      console.warn('[filters] mod log send failed:', e.message);
    }
  }
  return true;
}

/* ---------- Scam links (known patterns) ---------- */
const SCAM_PATTERNS = [
  /discord[-.]?(nitro|gift|free)[-.\w]*\.(?:ru|com|net|org|xyz|cn|site|tk|ml|ga|cf|gq|top|info)/i,
  /dlscord|discrod|disc0rd|discordgift|disc\-app|disoord/i,
  /steam-?community\.(?:ru|cn|co|tk|ml)/i,
  /free[-.]?(nitro|steam|csgo|robux)[-.\w]*\.(?:com|ru|xyz|site|tk|ml)/i,
  /(?:click\s*here|free\s*nitro|free\s*gift).{0,40}https?:\/\//i,
  /@everyone.{0,120}https?:\/\/(?!(?:discord\.com|cdn\.discordapp\.com|media\.discordapp\.net|github\.com|youtube\.com|twitch\.tv|ldf-devs\.mysellauth\.com))/i,
];

function isScam(content) {
  return SCAM_PATTERNS.some((rx) => rx.test(content));
}

/* ---------- "Bonjour alone" auto-reply (TICKETS ONLY, opener only) ---------- */
const GREETINGS = /^(?:salut|yo|bonjour|bonsoir)[\s!.?]*$/i;

async function handleGreeting(msg) {
  try {
    await msg.reply({
      content:
        `👋 Salut <@${msg.author.id}> ! Pour qu'on te réponde plus vite, ` +
        `**décris directement ta demande** (produit concerné, numéro de commande, message d'erreur, capture d'écran…).`,
      allowedMentions: { users: [msg.author.id] },
    });
  } catch {}
}

/* ---------- Public dispatcher ---------- */
export async function handleMessage(msg, env = {}) {
  if (!msg || msg.author?.bot || !msg.guild) return;
  const content = msg.content ?? '';
  if (!content.trim()) return;

  // 0) Banned words (silent timeout + mod-log) — highest priority
  if (await checkBannedWords(msg, env)) return;

  // 1) Scam
  if (isScam(content)) {
    try { await msg.delete(); } catch {}
    try {
      await msg.channel.send(`⚠️ <@${msg.author.id}> — message supprimé (lien suspect détecté).`);
    } catch {}
    auditRecord('scam_blocked', {
      user: { id: msg.author.id, tag: msg.author.tag },
      channelId: msg.channel.id,
      content: content.slice(0, 300),
    });
    if (env.MOD_LOG_CHANNEL_ID) {
      try {
        const ch = await msg.client.channels.fetch(env.MOD_LOG_CHANNEL_ID);
        await ch.send(`🛡️ Scam bloqué — <@${msg.author.id}> dans <#${msg.channel.id}> : \`${content.slice(0, 180)}\``);
      } catch {}
    }
    return;
  }

  // 2) Spam (duplicates / burst)
  const buf = pushMsg(msg.author.id, content);
  const duplicates = buf.filter((m) => m.content === content).length;
  const bursts = buf.length;
  if (duplicates >= SPAM_DUP_LIMIT || bursts >= SPAM_BURST_LIMIT) {
    try {
      const member = await msg.guild.members.fetch(msg.author.id);
      await member.timeout(TIMEOUT_MS, 'Spam (duplicates/burst)');
    } catch (e) {
      console.warn('[filters] timeout failed', e.message);
    }
    // delete recent messages from this user in this channel
    try {
      const recent = await msg.channel.messages.fetch({ limit: 20 });
      const mine = recent.filter((m) => m.author.id === msg.author.id).first(SPAM_BURST_LIMIT);
      for (const m of mine) {
        m.delete().catch(() => {});
      }
    } catch {}
    try {
      await msg.channel.send(`🔇 <@${msg.author.id}> a été timeout 10min pour spam.`);
    } catch {}
    userBuffers.delete(msg.author.id);
    auditRecord('spam_timeout', {
      user: { id: msg.author.id, tag: msg.author.tag },
      channelId: msg.channel.id,
      duplicates,
      bursts,
    });
    if (env.MOD_LOG_CHANNEL_ID) {
      try {
        const ch = await msg.client.channels.fetch(env.MOD_LOG_CHANNEL_ID);
        await ch.send(`🛡️ Spam — <@${msg.author.id}> timeout 10min (${duplicates} dups / ${bursts} msgs en 10s).`);
      } catch {}
    }
    return;
  }

  // 3) "salut/yo/bonjour/bonsoir" alone — only inside ticket channels, only from opener
  if (GREETINGS.test(content.trim()) && isTicketChannel(msg.channel.id)) {
    const info = getTicketInfo(msg.channel.id);
    if (info && info.userId === msg.author.id) {
      await handleGreeting(msg);
    }
    return;
  }
}
