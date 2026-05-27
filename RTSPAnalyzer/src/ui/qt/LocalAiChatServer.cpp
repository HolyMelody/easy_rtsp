#include "LocalAiChatServer.h"

#include "RTSPAnalysisPage.h"
#include "ui/qt/AiAnalysisOrchestrator.h"

#include <QDateTime>
#include <QEventLoop>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QMetaObject>
#include <QThread>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QRegularExpression>
#include <QUrlQuery>
#include <algorithm>
#include <type_traits>

namespace nccs {

namespace {

QString escapeHtml(const QString& text)
{
    return text.toHtmlEscaped().replace("\n", "<br>");
}

QString renderInlineMarkdown(QString text)
{
    text.replace("&", "&amp;");
    text.replace("<", "&lt;");
    text.replace(">", "&gt;");

    static const QRegularExpression boldRx(R"(\*\*(.+?)\*\*)");
    static const QRegularExpression italicRx(R"(\*(.+?)\*)");
    static const QRegularExpression codeRx(R"(`([^`]+)`)"); // intentional small inline formatting helper
    text.replace(codeRx, "<code>$1</code>");
    text.replace(boldRx, "<strong>$1</strong>");
    text.replace(italicRx, "<em>$1</em>");
    return text;
}

QString renderMarkdownWithHtmlBlocks(const QString& markdown)
{
    QString out;
    const QStringList lines = markdown.split('\n');
    bool inList = false;
    bool inOrderedList = false;
    bool inCode = false;
    bool inTable = false;
    bool tableHeaderDone = false;

    auto closeList = [&]() {
        if (inList) {
            out += "</ul>";
            inList = false;
        }
        if (inOrderedList) {
            out += "</ol>";
            inOrderedList = false;
        }
    };
    auto closeTable = [&]() {
        if (inTable) {
            out += "</tbody></table>";
            inTable = false;
            tableHeaderDone = false;
        }
    };

    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();

        if (line.startsWith("```")) {
            closeList();
            closeTable();
            if (inCode) {
                out += "</code></pre>";
                inCode = false;
            } else {
                out += "<pre style='background:#0f172a;color:#e2e8f0;padding:12px;border-radius:12px;overflow:auto;'><code>";
                inCode = true;
            }
            continue;
        }
        if (inCode) {
            out += rawLine.toHtmlEscaped() + "\n";
            continue;
        }

        if (line.isEmpty()) {
            closeList();
            closeTable();
            out += "<div style='height:8px;'></div>";
            continue;
        }

        if (line.startsWith("|") && line.endsWith("|") && line.count('|') >= 2) {
            const QStringList cells = line.mid(1, line.size() - 2).split('|');
            const bool isSeparator = std::all_of(cells.begin(), cells.end(), [](const QString& cell) {
                const QString trimmed = cell.trimmed();
                return !trimmed.isEmpty() && trimmed.count('-') >= qMax(1, trimmed.size() / 2);
            });
            if (isSeparator) {
                continue;
            }
            closeList();
            if (!inTable) {
                out += "<table style='width:100%;border-collapse:collapse;margin:8px 0;border:1px solid #CBD5E1;border-radius:10px;overflow:hidden;'>";
                out += "<tbody>";
                inTable = true;
            }
            out += "<tr>";
            for (const QString& cell : cells) {
                out += "<td style='border:1px solid #CBD5E1;padding:6px 8px;vertical-align:top;'>";
                out += renderInlineMarkdown(cell.trimmed());
                out += "</td>";
            }
            out += "</tr>";
            continue;
        }

        closeTable();

        if (line.startsWith("### ")) {
            closeList();
            out += "<h3 style='margin:10px 0 6px 0;font-size:15px;'>" + renderInlineMarkdown(line.mid(4)) + "</h3>";
            continue;
        }
        if (line.startsWith("## ")) {
            closeList();
            out += "<h2 style='margin:12px 0 8px 0;font-size:17px;'>" + renderInlineMarkdown(line.mid(3)) + "</h2>";
            continue;
        }
        if (line.startsWith("# ")) {
            closeList();
            out += "<h1 style='margin:14px 0 8px 0;font-size:19px;'>" + renderInlineMarkdown(line.mid(2)) + "</h1>";
            continue;
        }
        if (line == "---" || line == "***") {
            closeList();
            out += "<hr style='border:none;border-top:1px solid #E2E8F0;margin:12px 0;'>";
            continue;
        }
        if (line.startsWith("- ") || line.startsWith("* ")) {
            if (inOrderedList) {
                out += "</ol>";
                inOrderedList = false;
            }
            if (!inList) {
                out += "<ul style='margin:6px 0 6px 20px;padding:0;'>";
                inList = true;
            }
            out += "<li style='margin:4px 0;'>" + renderInlineMarkdown(line.mid(2)) + "</li>";
            continue;
        }
        {
            static const QRegularExpression orderedListRx(R"(^(\d+)\.\s+)");
            const auto match = orderedListRx.match(rawLine);
            if (match.hasMatch()) {
                if (inList) {
                    out += "</ul>";
                    inList = false;
                }
                if (!inOrderedList) {
                    out += "<ol style='margin:6px 0 6px 20px;padding:0;'>";
                    inOrderedList = true;
                }
                out += "<li style='margin:4px 0;'>" + renderInlineMarkdown(rawLine.mid(match.capturedLength())) + "</li>";
                continue;
            }
        }

        closeList();
        out += "<p style='margin:6px 0;line-height:1.62;'>" + renderInlineMarkdown(rawLine) + "</p>";
    }

    if (inCode) {
        out += "</code></pre>";
    }
    closeList();
    closeTable();
    return out;
}

QString chatBubbleHtml(const QVariantMap& message)
{
    const QString role = message.value("role").toString();
    const QString content = message.value("content").toString();
    const QString timestamp = message.value("timestamp").toString().toHtmlEscaped();
    const QString align = role == "user" ? "right" : "left";
    const QString bubbleBg = role == "user" ? "#EFF6FF" : (role == "assistant" ? "#F8FAFC" : "#FFF7ED");
    const QString border = role == "user" ? "#BFDBFE" : (role == "assistant" ? "#E2E8F0" : "#FED7AA");
    const QString labelColor = role == "user" ? "#1D4ED8" : (role == "assistant" ? "#334155" : "#9A3412");
    const QString width = role == "system" ? "92%" : "78%";
    const QString borderRadius = role == "user" ? "18px 18px 4px 18px" : "18px 18px 18px 4px";
    const QString roleBadge = role == "user" ? "You" : (role == "assistant" ? "AI" : "System");

    return QString(
        "<div style='margin:10px 0;text-align:%1;'>"
        "<div style='display:inline-block;max-width:%2;text-align:left;'>"
        "<div style='font-size:11px;color:%3;font-weight:800;letter-spacing:0.5px;text-transform:uppercase;margin:0 8px 5px 8px;'>%4 <span style='color:#94A3B8;font-weight:600;text-transform:none;letter-spacing:0;'>%5</span></div>"
        "<div style='background:%6;border:1px solid %7;border-radius:%8;padding:12px 14px;line-height:1.55;color:#0F172A;'>%9</div>"
        "</div>"
        "</div>")
        .arg(align)
        .arg(width)
        .arg(labelColor)
        .arg(roleBadge.toHtmlEscaped())
        .arg(timestamp)
        .arg(bubbleBg)
        .arg(border)
        .arg(borderRadius)
        .arg(renderMarkdownWithHtmlBlocks(content));
}

QString buildIndexPage(int port)
{
    return QString(R"HTML(
<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>RTSP Analyzer AI Chat</title>
  <style>
    :root {
      color-scheme: light;
      --bg: #0b1220;
      --surface: rgba(255,255,255,0.94);
      --surface-soft: rgba(255,255,255,0.78);
      --muted: #64748b;
      --line: #d7e0ee;
      --accent: #2563eb;
      --accent-2: #0f766e;
      --accent-3: #7c3aed;
      --text: #0f172a;
      --shadow: 0 24px 60px rgba(15, 23, 42, 0.10);
    }
    * { box-sizing: border-box; }
    html, body { height: 100%; }
    body {
      margin: 0;
      font-family: Segoe UI, Arial, sans-serif;
      background:
        radial-gradient(circle at top left, rgba(37,99,235,0.22), transparent 30%),
        radial-gradient(circle at top right, rgba(124,58,237,0.15), transparent 28%),
        linear-gradient(180deg, #f4f7fb 0%, #eef3fb 48%, #dde7f3 100%);
      color: var(--text);
      overflow: hidden;
    }
    .wrap {
      max-width: 1480px;
      height: 100vh;
      margin: 0 auto;
      padding: 16px;
      display: grid;
      grid-template-rows: auto minmax(0, 1fr);
      gap: 14px;
    }
    .card {
      background: var(--surface);
      border: 1px solid rgba(215,224,238,0.95);
      border-radius: 18px;
      box-shadow: var(--shadow);
      backdrop-filter: blur(12px);
    }
    .topbar {
      display: flex;
      justify-content: space-between;
      gap: 14px;
      align-items: center;
      padding: 14px 16px;
    }
    .brand h1 { margin: 0 0 6px 0; font-size: 24px; }
    .brand p { margin: 0; color: var(--muted); line-height: 1.45; }
    .top-actions {
      display: flex;
      gap: 10px;
      flex-wrap: wrap;
      justify-content: flex-end;
    }
    .meta {
      display: grid;
      grid-template-columns: repeat(4, minmax(0, 1fr));
      gap: 10px;
      margin-top: 14px;
    }
    .pill {
      padding: 10px 12px;
      border: 1px solid var(--line);
      border-radius: 14px;
      background: #fff;
      font-size: 13px;
    }
    .pill b { display: block; margin-bottom: 4px; }
    .toolbar, .subtoolbar {
      display: flex;
      gap: 10px;
      align-items: center;
      margin-top: 14px;
      flex-wrap: wrap;
    }
    button {
      border: none;
      border-radius: 12px;
      padding: 11px 14px;
      font-weight: 700;
      cursor: pointer;
    }
    .primary { background: var(--accent); color: white; }
    .secondary { background: #fff; color: var(--text); border: 1px solid var(--line); }
    .layout {
      display: grid;
      grid-template-columns: minmax(0, 1fr) 320px;
      gap: 14px;
      min-height: 0;
      align-items: stretch;
    }
    .chat-panel {
      display: grid;
      grid-template-rows: auto minmax(0, 1fr) auto;
      min-height: 0;
      overflow: hidden;
    }
    .chat-head, .sidebar-head {
      padding: 14px 16px;
      border-bottom: 1px solid var(--line);
      background: rgba(255,255,255,0.68);
      font-weight: 700;
    }
    .messages {
      padding: 14px;
      overflow: auto;
      flex: 1;
      min-height: 0;
      max-height: calc(100vh - 290px);
    }
    .composer {
      padding: 14px;
      border-top: 1px solid var(--line);
      background: rgba(255,255,255,0.96);
    }
    textarea {
      width: 100%;
      min-height: 92px;
      resize: vertical;
      border-radius: 14px;
      border: 1px solid var(--line);
      padding: 12px;
      font: inherit;
      margin-bottom: 10px;
      background: #fff;
    }
    .row { display: flex; gap: 10px; }
    .row > * { flex: 1; }
    .sidebar {
      overflow: hidden;
      display: flex;
      flex-direction: column;
      min-height: 0;
      width: 320px;
    }
    .panel-body {
      padding: 14px;
      overflow: auto;
      flex: 1;
      min-height: 0;
    }
    .context-box {
      white-space: pre-wrap;
      margin: 0;
      font-family: Consolas, monospace;
      font-size: 12px;
      line-height: 1.55;
      color: #0f172a;
    }
    .hint {
      font-size: 12px;
      color: var(--muted);
      line-height: 1.6;
      margin-top: 10px;
    }
    .status { color: var(--accent-2); font-weight: 700; }
    .message pre, .message code, .message table { max-width: 100%; }
    .message pre { white-space: pre-wrap; }
    .message img { max-width: 100%; }
    .sidebar-compact .panel-body { display: none; }
    .sidebar-compact { width: 220px; }
    .sidebar-expanded { width: 100%; }
    @media (max-width: 980px) {
      body { overflow: auto; }
      .wrap { height: auto; min-height: 100vh; }
      .topbar, .layout { grid-template-columns: 1fr; }
      .meta { grid-template-columns: repeat(2, minmax(0, 1fr)); }
      .layout { grid-template-columns: 1fr; }
      .sidebar { order: 2; width: auto; }
    }
  </style>
</head>
<body>
<div class="wrap">
  <div class="card topbar">
    <div class="brand">
      <h1>RTSP Analyzer AI Chat</h1>
      <p>Local browser entry for the AI tab on <span class="status">127.0.0.1:%1</span>. Use it as the main conversation surface, not as a transcript export.</p>
      <div class="meta">
        <div class="pill"><b>Transport</b>localhost HTTP</div>
        <div class="pill"><b>Rendering</b>Markdown + tables + code blocks</div>
        <div class="pill"><b>Tools</b>Qt-owned execution</div>
        <div class="pill"><b>Context</b>Cached snapshot API</div>
      </div>
    </div>
    <div class="top-actions">
      <button class="secondary" id="refreshBtn">Refresh Context</button>
      <button class="secondary" id="reloadBtn">Reload Messages</button>
      <button class="secondary" id="toggleContextBtn">Hide Context</button>
      <button class="secondary" id="clearBtn">Clear Chat</button>
      <button class="primary" id="sendBtn">Send</button>
    </div>
  </div>
  <div class="layout">
    <div class="card chat-panel">
      <div class="chat-head">Conversation</div>
      <div class="messages" id="messages"></div>
      <div class="composer">
        <textarea id="prompt" placeholder="Ask about the current diagnostic session."></textarea>
        <div class="row">
          <button class="primary" id="sendBottomBtn">Send</button>
          <button class="secondary" id="newLineBtn" type="button">Newline</button>
        </div>
        <div class="hint">Enter sends, Shift+Enter inserts a newline. The input stays visible while the message list scrolls independently.</div>
      </div>
    </div>
    <div class="card sidebar" id="contextSidebar">
      <div class="sidebar-head">Context</div>
      <div class="panel-body">
        <pre id="contextBox" class="context-box">Loading...</pre>
        <div class="hint" id="sessionMeta" style="margin-top:12px;">Loading...</div>
      </div>
    </div>
  </div>
</div>
<script>
const state = { messages: [], contextVisible: true, busy: false };
function esc(text) {
  return String(text)
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;');
}
function renderMarkdown(text) {
  const lines = String(text || '').split('\n');
  let out = '';
  let inList = false;
  let inOrdered = false;
  let inCode = false;
  let inTable = false;
  const closeBlocks = () => {
    if (inList) { out += '</ul>'; inList = false; }
    if (inOrdered) { out += '</ol>'; inOrdered = false; }
    if (inTable) { out += '</tbody></table>'; inTable = false; }
  };
  for (const raw of lines) {
    const line = raw.trim();
    if (line.startsWith('```')) {
      if (inCode) { out += '</code></pre>'; inCode = false; }
      else { closeBlocks(); out += "<pre style='background:#0f172a;color:#e2e8f0;padding:12px;border-radius:12px;overflow:auto;'><code>"; inCode = true; }
      continue;
    }
    if (inCode) {
      out += esc(raw) + '\n';
      continue;
    }
    if (!line) {
      closeBlocks();
      out += '<div style="height:8px;"></div>';
      continue;
    }
    if (line.startsWith('|') && line.endsWith('|') && line.split('|').length >= 3) {
      closeBlocks();
      const cells = line.slice(1, -1).split('|');
      if (!inTable) { out += "<table style='width:100%;border-collapse:collapse;margin:8px 0;border:1px solid #cbd5e1;border-radius:10px;overflow:hidden;'><tbody>"; inTable = true; }
      out += '<tr>' + cells.map(cell => `<td style="border:1px solid #cbd5e1;padding:6px 8px;vertical-align:top;">${esc(cell.trim())}</td>`).join('') + '</tr>';
      continue;
    }
    if (line.startsWith('### ')) { closeBlocks(); out += `<h3 style="margin:10px 0 6px 0;font-size:15px;">${esc(line.slice(4))}</h3>`; continue; }
    if (line.startsWith('## ')) { closeBlocks(); out += `<h2 style="margin:12px 0 8px 0;font-size:17px;">${esc(line.slice(3))}</h2>`; continue; }
    if (line.startsWith('# ')) { closeBlocks(); out += `<h1 style="margin:14px 0 8px 0;font-size:19px;">${esc(line.slice(2))}</h1>`; continue; }
    if (line === '---' || line === '***') { closeBlocks(); out += "<hr style='border:none;border-top:1px solid #e2e8f0;margin:12px 0;'>"; continue; }
    if (line.startsWith('- ') || line.startsWith('* ')) {
      if (inOrdered) { out += '</ol>'; inOrdered = false; }
      if (!inList) { out += "<ul style='margin:6px 0 6px 20px;padding:0;'>"; inList = true; }
      out += `<li style="margin:4px 0;">${esc(line.slice(2)).replaceAll('**', '').replaceAll('`', '')}</li>`;
      continue;
    }
    const ordered = raw.match(/^(\d+)\.\s+/);
    if (ordered) {
      if (inList) { out += '</ul>'; inList = false; }
      if (!inOrdered) { out += "<ol style='margin:6px 0 6px 20px;padding:0;'>"; inOrdered = true; }
      out += `<li style="margin:4px 0;">${esc(raw.slice(ordered[0].length))}</li>`;
      continue;
    }
    closeBlocks();
    out += `<p style="margin:6px 0;line-height:1.62;">${esc(raw)}</p>`;
  }
  if (inCode) out += '</code></pre>';
  closeBlocks();
  return out;
}
function render() {
  const root = document.getElementById('messages');
  root.innerHTML = state.messages.map(m => `
    <div class="message" style="margin:10px 0;text-align:${m.role === 'user' ? 'right' : 'left'};">
      <div style="display:inline-block;max-width:${m.role === 'system' ? '92%' : '84%'};text-align:left;">
        <div style="font-size:11px;color:${m.role === 'user' ? '#1d4ed8' : '#334155'};font-weight:800;letter-spacing:.5px;text-transform:uppercase;margin:0 8px 5px 8px;">
          ${m.role === 'user' ? 'You' : (m.role === 'assistant' ? 'AI' : 'System')}
          <span style="color:#94a3b8;font-weight:600;text-transform:none;">${esc(m.timestamp || '')}</span>
        </div>
        <div style="background:${m.role === 'user' ? '#eff6ff' : (m.role === 'assistant' ? '#f8fafc' : '#fff7ed')};border:1px solid ${m.role === 'user' ? '#bfdbfe' : (m.role === 'assistant' ? '#e2e8f0' : '#fed7aa')};border-radius:${m.role === 'user' ? '18px 18px 4px 18px' : '18px 18px 18px 4px'};padding:12px 14px;line-height:1.6;color:#0f172a;">
          ${renderMarkdown(m.content)}
        </div>
      </div>
    </div>`).join('');
  root.scrollTop = root.scrollHeight;
}
async function loadContext() {
  const res = await fetch('/api/context');
  const json = await res.json();
  const context = json.context || {};
  document.getElementById('contextBox').textContent = JSON.stringify(context, null, 2);
  document.getElementById('sessionMeta').textContent = [
    `Active URL: ${context.session_summary?.active_url || context.session_summary?.target_url || 'n/a'}`,
    `Status: ${context.session_summary?.status || 'n/a'}`,
    `Dirty: ${context.context_layers?.views?.ai_analysis?.context_dirty ? 'yes' : 'no'}`,
    `Chat messages: ${context.context_layers?.views?.ai_analysis?.chat_message_count ?? 0}`,
    `Server: ${json.server?.base_url || 'n/a'}`
  ].join('\n');
}
async function loadMessages() {
  try {
    const res = await fetch('/api/messages');
    const json = await res.json();
    state.messages = Array.isArray(json.messages) ? json.messages : [];
    render();
  } catch (err) {
    document.getElementById('sessionMeta').textContent = 'Failed to load messages: ' + err;
  }
}
async function sendMessage() {
  if (state.busy) return;
  const prompt = document.getElementById('prompt').value.trim();
  if (!prompt) return;
  const historySnapshot = state.messages.slice();
  document.getElementById('prompt').value = '';
  state.busy = true;
  setButtonsDisabled(true);
  const thinkingEntry = {
    role: 'assistant',
    content: 'AI is thinking...',
    timestamp: new Date().toISOString()
  };
  state.messages.push(thinkingEntry);
  render();
  try {
    const res = await fetch('/api/chat', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ question: prompt, history: historySnapshot })
    });
    const raw = await res.text();
    let json = {};
    try {
      json = raw ? JSON.parse(raw) : {};
    } catch (parseErr) {
      json = { ok: false, error: 'Invalid JSON response', raw };
    }
    await loadMessages();
    await loadContext();
    if (!json.ok) {
      const detail = [
        `HTTP ${res.status} ${res.statusText}`,
        json.error || '(empty)',
        json.provider_reason ? `Provider reason: ${json.provider_reason}` : '',
        json.endpoint ? `Endpoint: ${json.endpoint}` : '',
        json.timed_out ? 'Timed out on the local proxy' : ''
      ].filter(Boolean).join('\n');
      state.messages.push({ role: 'system', content: detail, timestamp: new Date().toISOString() });
      render();
    }
  } catch (err) {
    state.messages = state.messages.filter(m => m.content !== 'AI is thinking...');
    state.messages.push({ role: 'system', content: String(err), timestamp: new Date().toISOString() });
    render();
  } finally {
    state.busy = false;
    setButtonsDisabled(false);
  }
}
function setButtonsDisabled(disabled) {
  ['sendBtn', 'sendBottomBtn', 'refreshBtn', 'reloadBtn', 'toggleContextBtn', 'clearBtn', 'newLineBtn'].forEach(id => {
    const el = document.getElementById(id);
    if (el) el.disabled = disabled && (id === 'sendBtn' || id === 'sendBottomBtn');
  });
  document.body.style.cursor = disabled ? 'progress' : '';
}
function toggleContext() {
  state.contextVisible = !state.contextVisible;
  const sidebar = document.getElementById('contextSidebar');
  const btn = document.getElementById('toggleContextBtn');
  const layout = document.querySelector('.layout');
  if (sidebar) {
    sidebar.style.display = state.contextVisible ? 'flex' : 'none';
    sidebar.classList.toggle('sidebar-compact', !state.contextVisible);
  }
  if (layout) {
    layout.style.gridTemplateColumns = state.contextVisible ? 'minmax(0, 1fr) 320px' : 'minmax(0, 1fr)';
  }
  if (btn) {
    btn.textContent = state.contextVisible ? 'Hide Context' : 'Show Context';
  }
}
document.getElementById('sendBtn').addEventListener('click', sendMessage);
document.getElementById('sendBottomBtn').addEventListener('click', sendMessage);
document.getElementById('refreshBtn').addEventListener('click', loadContext);
document.getElementById('reloadBtn').addEventListener('click', loadMessages);
document.getElementById('clearBtn').addEventListener('click', async () => {
  await fetch('/api/clear', { method: 'POST' }).catch(() => {});
  state.messages = [];
  render();
  await loadContext();
});
document.getElementById('toggleContextBtn').addEventListener('click', toggleContext);
document.getElementById('newLineBtn').addEventListener('click', () => {
  const prompt = document.getElementById('prompt');
  prompt.value = `${prompt.value}\n`;
  prompt.focus();
});
document.getElementById('prompt').addEventListener('keydown', (ev) => {
  if (ev.key === 'Enter' && !ev.shiftKey) {
    ev.preventDefault();
    sendMessage();
  }
});
setButtonsDisabled(false);
toggleContext();
toggleContext();
loadMessages().then(loadContext).catch(err => {
  document.getElementById('sessionMeta').textContent = 'Failed to load context: ' + err;
});
</script>
</body>
</html>
)HTML").arg(port);
}

} // namespace

LocalAiChatServer::LocalAiChatServer(RTSPAnalysisPage* page, QObject* parent)
    : QObject(parent), m_page(page), m_server(new QTcpServer(this))
{
    connect(m_server, &QTcpServer::newConnection, this, &LocalAiChatServer::onNewConnection, Qt::DirectConnection);
}

LocalAiChatServer::~LocalAiChatServer()
{
    stop();
}

void LocalAiChatServer::onNewConnection()
{
    if (!m_server) {
        return;
    }

    while (m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        if (!socket) {
            continue;
        }
        handleClient(socket);
    }
}

bool LocalAiChatServer::start(quint16 preferredPort)
{
    if (m_server->isListening()) {
        return true;
    }
    const quint16 portsToTry[] = { preferredPort, quint16(preferredPort + 1), quint16(preferredPort + 2) };
    for (quint16 port : portsToTry) {
        if (m_server->listen(QHostAddress::LocalHost, port)) {
            m_port = port;
            return true;
        }
    }
    return false;
}

void LocalAiChatServer::stop()
{
    if (m_server->isListening()) {
        m_server->close();
    }
    m_port = 0;
}

bool LocalAiChatServer::isRunning() const
{
    return m_server->isListening();
}

QUrl LocalAiChatServer::baseUrl() const
{
    QUrl url;
    url.setScheme("http");
    url.setHost("127.0.0.1");
    url.setPort(m_port);
    return url;
}

void LocalAiChatServer::onWorkerStarted()
{
    m_workerReady = true;
}

void LocalAiChatServer::onWorkerFinished()
{
    m_workerReady = false;
}

namespace {

template <typename Func>
auto invokeOnPageBlocking(RTSPAnalysisPage* page, Func&& func)
    -> std::invoke_result_t<Func>
{
    using Result = std::invoke_result_t<Func>;
    if (!page) {
        if constexpr (std::is_void_v<Result>) {
            return;
        } else {
            return Result{};
        }
    }
    if (page->thread() == QThread::currentThread()) {
        if constexpr (std::is_void_v<Result>) {
            func();
            return;
        } else {
            return func();
        }
    }
    if constexpr (std::is_void_v<Result>) {
        QMetaObject::invokeMethod(page, [&]() {
            func();
        }, Qt::BlockingQueuedConnection);
    } else {
        Result result{};
        QMetaObject::invokeMethod(page, [&]() {
            result = func();
        }, Qt::BlockingQueuedConnection);
        return result;
    }
}

} // namespace

QString LocalAiChatServer::buildBrowserHistorySummary(const QJsonArray& messages, int maxTurns) const
{
    QStringList lines;
    int appended = 0;
    for (int i = messages.size() - 1; i >= 0 && appended < maxTurns; --i) {
        const QJsonObject msg = messages.at(i).toObject();
        const QString role = msg.value("role").toString().trimmed();
        QString content = msg.value("content").toString().trimmed();
        if (role.isEmpty() || content.isEmpty()) {
            continue;
        }
        if (content == "AI is thinking...") {
            continue;
        }
        content = content.left(320).replace('\n', ' ');
        lines << QString("%1: %2").arg(role, content);
        ++appended;
    }
    lines.removeDuplicates();
    lines.removeAll(QString());
    std::reverse(lines.begin(), lines.end());
    return lines.join("\n");
}

bool LocalAiChatServer::fetchRuntimeConfig(AiRuntimeConfig* config, QJsonObject* contextSnapshot) const
{
    if (!config || !m_page) {
        return false;
    }
    const auto runtime = invokeOnPageBlocking(m_page, [this]() {
        AiRuntimeConfig runtimeConfig;
        const QString baseUrlText = m_page->m_aiBaseUrlInput ? m_page->m_aiBaseUrlInput->text().trimmed() : QString();
        const QString apiKey = m_page->m_aiApiKeyInput ? m_page->m_aiApiKeyInput->text().trimmed() : QString();
        const QString model = m_page->m_aiModelCombo ? m_page->m_aiModelCombo->currentText().trimmed() : QString();
        const int configuredTimeoutMs = m_page->m_aiTimeoutInput ? m_page->m_aiTimeoutInput->text().toInt() : 15000;
        const double temperature = m_page->m_aiTemperatureInput ? m_page->m_aiTemperatureInput->text().toDouble() : 0.2;
        const int maxTokens = m_page->m_aiMaxTokensInput ? qMax(1024, m_page->m_aiMaxTokensInput->text().toInt()) : 16384;

        QUrl baseUrl(baseUrlText);
        if (!baseUrl.isValid() || baseUrl.scheme().isEmpty() || baseUrl.host().isEmpty()) {
            return runtimeConfig;
        }
        QString path = baseUrl.path();
        if (path.endsWith('/')) {
            path.chop(1);
        }
        if (!path.endsWith("/v1")) {
            path += "/v1";
        }
        runtimeConfig.baseUrl = baseUrl.scheme() + "://" + baseUrl.host() + (baseUrl.port() > 0 ? ":" + QString::number(baseUrl.port()) : QString()) + path;
        runtimeConfig.apiKey = apiKey;
        runtimeConfig.model = model;
        // Align the browser proxy with the main Qt client so slower models do not
        // fail just because the web surface uses a shorter default timeout.
        runtimeConfig.timeoutMs = qMax(60000, configuredTimeoutMs);
        runtimeConfig.temperature = temperature;
        runtimeConfig.maxTokens = maxTokens;
        return runtimeConfig;
    });

    *config = runtime;
    if (config->baseUrl.isEmpty()) {
        return false;
    }

    if (contextSnapshot) {
        *contextSnapshot = invokeOnPageBlocking(m_page, [this]() {
            return m_page->cachedAiContextSnapshot(false);
        });
    }
    return !config->apiKey.isEmpty() && !config->model.isEmpty();
}

QJsonObject LocalAiChatServer::executeToolOnPage(const QString& toolName,
                                                 const QJsonObject& arguments,
                                                 bool includeSensitive,
                                                 QString* error) const
{
    if (!m_page) {
        if (error) {
            *error = "page is unavailable";
        }
        return QJsonObject();
    }
    QString localError;
    const QJsonObject result = invokeOnPageBlocking(m_page, [this, &toolName, &arguments, includeSensitive, &localError]() {
        return m_page->executeLocalAiToolCall(toolName, arguments, includeSensitive, &localError);
    });
    if (error) {
        *error = localError;
    }
    return result;
}

LocalAiChatServer::ChatResult LocalAiChatServer::runChatPipeline(const QJsonObject& requestJson,
                                                                 const AiRuntimeConfig& runtimeConfig,
                                                                 const QJsonObject& contextSnapshot) const
{
    ChatResult result;
    if (runtimeConfig.baseUrl.isEmpty() || runtimeConfig.apiKey.isEmpty() || runtimeConfig.model.isEmpty()) {
        result.httpStatus = 400;
        result.statusText = "Bad Request";
        result.error = "AI provider config is incomplete";
        return result;
    }

    const QString question = requestJson.value("question").toString().trimmed();
    const QString priorHistory = buildBrowserHistorySummary(requestJson.value("history").toArray(), 6);
    const QJsonObject toolCatalog = AiAnalysisOrchestrator::buildToolCatalog(false);
    const QString systemPrompt = AiAnalysisOrchestrator::buildSystemPrompt();
    const QString toolPrompt = AiAnalysisOrchestrator::buildToolSelectionPrompt(question, contextSnapshot);
    QString scopedQuestion = question;
    if (!priorHistory.isEmpty()) {
        scopedQuestion += "\n\nRecent browser chat history:\n" + priorHistory;
    }
    scopedQuestion += "\n\n" + toolPrompt;

    const QString userContent = AiAnalysisOrchestrator::buildUserContent(
        scopedQuestion,
        QJsonDocument(contextSnapshot),
        toolCatalog,
        QStringList(),
        AiAnalysisOrchestrator::BudgetConfig());
    const QJsonObject body = AiAnalysisOrchestrator::buildMessageBody(
        runtimeConfig.model,
        runtimeConfig.temperature,
        systemPrompt,
        userContent,
        runtimeConfig.maxTokens);

    QNetworkAccessManager manager;
    QNetworkRequest request(QUrl(runtimeConfig.baseUrl + "/chat/completions"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "RTSPAnalyzer-LocalAiChat/1.0");
    request.setRawHeader("Authorization", QString("Bearer %1").arg(runtimeConfig.apiKey).toUtf8());

    QEventLoop loop;
    const QByteArray requestBody = QJsonDocument(body).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = manager.post(request, requestBody);
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timeout.start(runtimeConfig.timeoutMs);
    loop.exec();

    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString reason = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
    const QByteArray responsePayload = reply->readAll();
    const QString errorText = reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
    const auto networkError = reply->error();
    reply->deleteLater();

    result.httpStatus = httpStatus;
    result.statusText = reason;
    result.endpoint = request.url().toString(QUrl::RemoveUserInfo);

    if (networkError != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
        if (networkError == QNetworkReply::OperationCanceledError) {
            result.timedOut = true;
            result.error = QString("AI request timed out after %1 ms").arg(runtimeConfig.timeoutMs);
        } else {
            result.error = errorText.isEmpty()
                ? QString("HTTP %1 %2").arg(httpStatus).arg(reason)
                : errorText;
        }
        return result;
    }

    result.answer = AiAnalysisOrchestrator::extractCompletionText(responsePayload).trimmed();
    result.providerReason = AiAnalysisOrchestrator::extractFinishReason(responsePayload);

    QJsonArray toolCalls;
    bool finalFlag = true;
    QString toolReason;
    if (AiAnalysisOrchestrator::parseToolRequest(result.answer, &toolCalls, &finalFlag, &toolReason) && !toolCalls.isEmpty() && !finalFlag) {
        QStringList notes;
        for (const QJsonValue& callValue : toolCalls) {
            const QJsonObject callObj = callValue.toObject();
            const QString toolName = callObj.value("tool_name").toString().trimmed();
            const QJsonObject args = callObj.value("arguments").toObject();
            QString toolError;
            const QJsonObject toolResult = executeToolOnPage(toolName, args, false, &toolError);
            const QJsonObject envelope = AiAnalysisOrchestrator::normalizeToolEnvelope(
                toolName,
                args,
                toolResult,
                toolError,
                args.value("reason").toString().trimmed(),
                false);
            notes << QString::fromUtf8(QJsonDocument(envelope).toJson(QJsonDocument::Compact));
        }
        result.toolTrace = notes;
        result.answer = result.answer.isEmpty()
            ? QString("Tool request issued. Review returned tool notes and retry with a narrower question.")
            : result.answer;
    }

    result.ok = true;
    return result;
}

QByteArray LocalAiChatServer::parseBodyForPath(const QByteArray& request, QByteArray* method, QByteArray* path) const
{
    const int firstLineEnd = request.indexOf("\r\n");
    const QByteArray firstLine = firstLineEnd > 0 ? request.left(firstLineEnd) : QByteArray();
    const QList<QByteArray> parts = firstLine.split(' ');
    if (method) {
        *method = parts.size() > 0 ? parts.at(0) : QByteArrayLiteral("GET");
    }
    if (path) {
        *path = parts.size() > 1 ? parts.at(1) : QByteArrayLiteral("/");
    }
    const int headerEnd = request.indexOf("\r\n\r\n");
    return headerEnd >= 0 ? request.mid(headerEnd + 4) : QByteArray();
}

QByteArray LocalAiChatServer::buildHtmlPage() const
{
    return buildIndexPage(m_port).toUtf8();
}

QByteArray LocalAiChatServer::buildResponse(int statusCode,
                                            const QByteArray& statusText,
                                            const QByteArray& body,
                                            const QByteArray& contentType)
{
    QByteArray header;
    header += "HTTP/1.1 " + QByteArray::number(statusCode) + " " + statusText + "\r\n";
    header += "Content-Type: " + contentType + "; charset=utf-8\r\n";
    header += "Cache-Control: no-cache, no-store, must-revalidate\r\n";
    header += "Pragma: no-cache\r\n";
    header += "Expires: 0\r\n";
    header += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    header += "Connection: close\r\n\r\n";
    return header + body;
}

QByteArray LocalAiChatServer::routeRequest(const QByteArray& method,
                                           const QByteArray& path,
                                           const QByteArray& body,
                                           const QByteArray& contentType,
                                           int* statusCode,
                                           QByteArray* statusText)
{
    Q_UNUSED(contentType);
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        *statusCode = 200;
        *statusText = "OK";
        return buildHtmlPage();
    }
    if (method == "GET" && path == "/health") {
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("ok");
    }
    if (method == "GET" && path == "/api/context") {
        *statusCode = 200;
        *statusText = "OK";
        QJsonObject response;
        const QJsonObject context = m_page ? invokeOnPageBlocking(m_page, [this]() {
            return m_page->cachedAiContextSnapshot(false);
        }) : QJsonObject();
        response["context"] = context;
        response["chat_preview"] = m_page ? invokeOnPageBlocking(m_page, [this]() {
            return m_page->cachedAiContextPreviewText();
        }) : QString();
        response["server"] = QJsonObject{{"running", true}, {"port", int(m_port)}, {"base_url", baseUrl().toString()}};
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }
    if (method == "GET" && path == "/api/messages") {
        *statusCode = 200;
        *statusText = "OK";
        QJsonArray jsonMessages;
        if (m_page) {
            const QVariantList chatMessages = invokeOnPageBlocking(m_page, [this]() {
                return m_page->m_aiState.chatMessages;
            });
            for (const QVariant& value : chatMessages) {
                jsonMessages.append(QJsonObject::fromVariantMap(value.toMap()));
            }
        }
        QJsonObject response;
        response["messages"] = jsonMessages;
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }
    if (method == "POST" && path == "/api/clear") {
        if (m_page) {
            invokeOnPageBlocking(m_page, [this]() {
                m_page->onAiClearChatHistory();
            });
        }
        *statusCode = 200;
        *statusText = "OK";
        return QByteArrayLiteral("{\"ok\":true}");
    }
    if (method == "POST" && path == "/api/chat") {
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString question = req.value("question").toString().trimmed();
        if (question.isEmpty() || question == "__clear__") {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"error\":\"question is required\"}");
        }

        AiRuntimeConfig runtimeConfig;
        QJsonObject contextSnapshot;
        if (!fetchRuntimeConfig(&runtimeConfig, &contextSnapshot)) {
            *statusCode = 400;
            *statusText = "Bad Request";
            return QByteArrayLiteral("{\"error\":\"AI provider config is incomplete\"}");
        }

        if (m_page) {
            QMetaObject::invokeMethod(m_page, [this, question]() {
                if (m_page && m_page->m_aiStatusLabel) {
                    m_page->m_aiStatusLabel->setText(QString("Web chat received: %1").arg(question.left(80)));
                }
            }, Qt::QueuedConnection);
        }

        if (m_page) {
            invokeOnPageBlocking(m_page, [this, question]() {
                m_page->appendAiChatMessage("user", question);
            });
        }

        const ChatResult chat = runChatPipeline(req, runtimeConfig, contextSnapshot);
        QJsonObject response;
        response["ok"] = chat.ok;
        response["http_status"] = chat.httpStatus;
        response["status_text"] = chat.statusText;
        response["answer"] = chat.answer;
        response["error"] = chat.error;
        response["provider_reason"] = chat.providerReason;
        response["endpoint"] = chat.endpoint;
        response["timed_out"] = chat.timedOut;
        response["tool_trace"] = chat.toolTrace.isEmpty() ? QJsonArray() : QJsonArray::fromStringList(chat.toolTrace);

        if (m_page && chat.ok) {
            invokeOnPageBlocking(m_page, [this, &chat]() {
                m_page->appendAiChatMessage("assistant", chat.answer.isEmpty() ? QStringLiteral("(empty)") : chat.answer, true);
            });
        } else if (m_page && !chat.ok) {
            invokeOnPageBlocking(m_page, [this, &chat]() {
                m_page->appendAiChatMessage("assistant", chat.error.isEmpty() ? QStringLiteral("AI request failed") : chat.error, true);
            });
        }

        *statusCode = chat.ok ? 200 : (chat.httpStatus > 0 ? chat.httpStatus : 500);
        *statusText = chat.ok ? "OK" : "Internal Server Error";
        return QJsonDocument(response).toJson(QJsonDocument::Compact);
    }

    *statusCode = 404;
    *statusText = "Not Found";
    return QByteArrayLiteral("{\"error\":\"not found\"}");
}

void LocalAiChatServer::handleClient(QTcpSocket* socket)
{
    if (!socket) {
        return;
    }
    if (socket->thread() != m_server->thread()) {
        socket->moveToThread(m_server->thread());
    }
    socket->setParent(nullptr);
    socket->waitForReadyRead(250);
    const QByteArray request = socket->readAll();
    QByteArray method;
    QByteArray path;
    const QByteArray body = parseBodyForPath(request, &method, &path);

    int statusCode = 200;
    QByteArray statusText = "OK";
    const QByteArray responseBody = routeRequest(method, path, body, QByteArray(), &statusCode, &statusText);
    const QByteArray contentType = (path.startsWith("/api/") || path == "/health")
        ? QByteArrayLiteral("application/json")
        : QByteArrayLiteral("text/html");
    socket->write(buildResponse(statusCode, statusText, responseBody, contentType));
    socket->flush();
    socket->disconnectFromHost();
    socket->deleteLater();
}

} // namespace nccs
