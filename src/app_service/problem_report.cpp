// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_links/links.h"
#include "app_widgets/confirm_why_api.h"
#include "app_widgets/messages.h"
#include "app_service/problem_report.h"

#include "app_service/update_check.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace construe::app {

QString reportUrl() {
    const QByteArray env = qgetenv(REPORT_URL_ENV);
    return env.isEmpty() ? QString::fromLatin1(REPORT_URL) : QString::fromUtf8(env);
}

QString captchaUrl() {
    QUrl url(reportUrl());
    QString path = url.path();
    if (path.endsWith("/reports"))
        path.chop(int(qstrlen("reports")));
    else if (!path.endsWith('/'))
        path += '/';
    url.setPath(path + "captcha");
    return url.toString();
}

QString reportVersion() { return packageVersion(); }

QString reportOs() { return QSysInfo::prettyProductName() + " (" + QSysInfo::currentCpuArchitecture() + ")"; }

EmailCheck checkEmail(const QString& emailIn) {
    const QString e = emailIn.trimmed();
    if (e.isEmpty()) return {EmailIssue::Empty, {}};
    for (const QChar c : e)
        if (c.isSpace()) return {EmailIssue::Space, c};
    const qsizetype ats = e.count('@');
    if (ats == 0) return {EmailIssue::NoAt, {}};
    if (ats > 1) return {EmailIssue::ManyAt, {}};
    const qsizetype at = e.indexOf('@');
    const QString name = e.left(at), domain = e.mid(at + 1);
    if (name.isEmpty()) return {EmailIssue::NoName, {}};
    for (const QChar c : name)
        if (QStringView(u"<>\"',;").contains(c)) return {EmailIssue::BadChar, c};
    if (name.size() > 64) return {EmailIssue::NameTooLong, {}};
    if (domain.isEmpty()) return {EmailIssue::NoDomain, {}};
    for (const QChar c : domain) {
        const char16_t u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '-' || u == '.';
        if (!ok) return {EmailIssue::DomainChar, c};
    }
    if (!domain.contains('.')) return {EmailIssue::NoDot, {}};
    const QStringList labels = domain.split('.');
    for (const QString& l : labels)
        if (l.isEmpty()) return {EmailIssue::DotEdge, {}};
    for (const QString& l : labels)
        if (l.startsWith('-') || l.endsWith('-')) return {EmailIssue::HyphenEdge, {}};
    for (const QString& l : labels)
        if (l.size() > 63) return {EmailIssue::LabelTooLong, {}};
    if (e.size() > 254) return {EmailIssue::TooLong, {}};
    return {};
}

QString emailIssueText(const EmailCheck& c) {
    switch (c.issue) {
        case EmailIssue::None: return {};
        case EmailIssue::Empty: return text("ui.report.why.emailEmpty");
        case EmailIssue::Space: return text("ui.report.why.emailSpace");
        case EmailIssue::NoAt: return text("ui.report.why.emailNoAt");
        case EmailIssue::ManyAt: return text("ui.report.why.emailManyAt");
        case EmailIssue::NoName: return text("ui.report.why.emailNoName");
        case EmailIssue::BadChar: return text("ui.report.why.emailBadChar", {{"char", QString(c.ch)}});
        case EmailIssue::NameTooLong: return text("ui.report.why.emailNameTooLong");
        case EmailIssue::NoDomain: return text("ui.report.why.emailNoDomain");
        case EmailIssue::DomainChar: return text("ui.report.why.emailDomainChar", {{"char", QString(c.ch)}});
        case EmailIssue::NoDot: return text("ui.report.why.emailNoDot");
        case EmailIssue::DotEdge: return text("ui.report.why.emailDotEdge");
        case EmailIssue::HyphenEdge: return text("ui.report.why.emailHyphenEdge");
        case EmailIssue::LabelTooLong: return text("ui.report.why.emailLabelTooLong");
        case EmailIssue::TooLong: return text("ui.report.why.emailTooLong");
    }
    return {};
}

bool validEmail(const QString& email) { return checkEmail(email).issue == EmailIssue::None; }

bool canSendReport(const QString& description, const QString& email) { return !description.trimmed().isEmpty() && validEmail(email); }

QStringList ReportBlockers::all() const {
    QStringList out;
    for (const QString* s : {&description, &email, &captcha, &sending})
        if (!s->isEmpty()) out << *s;
    return out;
}

ReportBlockers reportBlockers(const ReportForm& f) {
    ReportBlockers b;
    if (f.description.trimmed().isEmpty()) b.description = text("ui.report.why.description");
    b.email = emailIssueText(checkEmail(f.email));
    if (f.captchaShown && f.captchaAnswer.trimmed().isEmpty()) b.captcha = text("ui.report.why.captcha");
    if (f.sending) b.sending = text("ui.report.why.sending");
    return b;
}

QString sendTooltip(const ReportBlockers& b) {
    return confirmWhyTooltip(text("ui.report.sendTip"), b.all());
}

CaptchaInputIssue captchaInputIssue(const QString& refused) {
    bool other = false;
    for (const QChar c : refused) {
        const char16_t u = c.unicode();
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')) continue;
        if (c.isLetter() && c.script() != QChar::Script_Latin) return CaptchaInputIssue::Layout;
        other = true;
    }
    return other ? CaptchaInputIssue::BadChar : CaptchaInputIssue::None;
}

QString uniqueName(const QString& name, const QStringList& names) {
    if (!names.contains(name)) return name;
    const qsizetype dot = name.lastIndexOf('.');
    const QString base = dot > 0 ? name.left(dot) : name, ext = dot > 0 ? name.mid(dot) : QString();
    for (int i = 2;; ++i) {
        const QString n = base + "-" + QString::number(i) + ext;
        if (!names.contains(n)) return n;
    }
}

namespace {

QByteArray imageType(const QString& name) {
    const QString l = name.toLower();
    return l.endsWith(".png") ? "image/png" : "image/jpeg";
}

QByteArray quoted(const QString& s) {
    QByteArray b = s.toUtf8();
    b.replace("\\", "\\\\").replace("\"", "\\\"").replace("\r", "%0D").replace("\n", "%0A");
    return "\"" + b + "\"";
}

}

namespace {

QByteArray encode(const QImage& img, const char* format, int quality) {
    QByteArray out;
    QBuffer buf(&out);
    if (!buf.open(QIODevice::WriteOnly) || !img.save(&buf, format, quality)) return {};
    return out;
}

bool pngSignature(const QByteArray& d) { return d.startsWith("\x89PNG\r\n\x1a\n"); }
bool jpegSignature(const QByteArray& d) { return d.startsWith("\xff\xd8\xff"); }

}

std::optional<ReportImage> reportImage(const QImage& imageIn) {
    if (imageIn.isNull()) return std::nullopt;
    QImage image = imageIn;
    if (std::max(image.width(), image.height()) > REPORT_IMAGE_MAX_SIDE)
        image = image.scaled(REPORT_IMAGE_MAX_SIDE, REPORT_IMAGE_MAX_SIDE, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray png = encode(image, "PNG", -1);
    if (png.isEmpty()) return std::nullopt;
    if (png.size() <= REPORT_IMAGE_MAX_BYTES) return ReportImage{png, "png"};
    QImage flat(image.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    {
        QPainter p(&flat);
        p.drawImage(0, 0, image);
    }
    const QByteArray jpeg = encode(flat, "JPEG", REPORT_IMAGE_JPEG_QUALITY);
    if (!jpeg.isEmpty() && jpeg.size() < png.size()) return ReportImage{jpeg, "jpg"};
    return ReportImage{png, "png"};
}

std::optional<ReportFile> reportImageFile(const QString& name, const QByteArray& data) {
    const QImage image = QImage::fromData(data);
    if (image.isNull()) return std::nullopt;
    const QString lower = name.toLower();
    const bool ownType = (pngSignature(data) && lower.endsWith(".png")) ||
                         (jpegSignature(data) && (lower.endsWith(".jpg") || lower.endsWith(".jpeg")));
    if (ownType && data.size() <= REPORT_IMAGE_MAX_BYTES && std::max(image.width(), image.height()) <= REPORT_IMAGE_MAX_SIDE)
        return ReportFile{name, data};
    const auto img = reportImage(image);
    if (!img) return std::nullopt;
    const qsizetype dot = name.lastIndexOf('.');
    const QString base = dot > 0 ? name.left(dot) : name;
    return ReportFile{(base.isEmpty() ? QStringLiteral("image") : base) + "." + img->ext, img->data};
}

QStringList reportLocalFiles(const QList<QUrl>& urls) {
    QStringList out;
    for (const QUrl& u : urls)
        if (u.isLocalFile() && !u.toLocalFile().isEmpty()) out << u.toLocalFile();
    return out;
}

bool reportImageExtension(const QString& name) {
    static const QStringList exts = {"png", "jpg", "jpeg", "bmp", "gif", "webp"};
    return exts.contains(QFileInfo(name).suffix().toLower());
}

ReportFilesResult reportFilesFromPaths(const QStringList& paths, int room) {
    ReportFilesResult r;
    for (const QString& p : paths) {
        const QFileInfo fi(p);
        const QString name = fi.fileName();
        if (!reportImageExtension(name) || !fi.isFile()) {
            r.notImages << name;
            continue;
        }
        if (fi.size() > REPORT_FILE_READ_MAX) {
            r.tooBig << name;
            continue;
        }
        if (int(r.files.size()) >= room) {
            r.overLimit = true;
            continue;
        }
        QFile f(p);
        const QByteArray data = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        if (auto img = reportImageFile(name, data)) r.files.push_back(*img);
        else r.notImages << name;
    }
    return r;
}

std::vector<ReportFile> reportDocumentFiles(const QString& name, const QByteArray& text, const QString& path, int room) {
    std::vector<ReportFile> out;
    if (room <= 0) return out;
    out.push_back({name, text});
    for (const auto& abs : api_links::Links::referencedFiles(text.toStdString(), path.toStdString(), room - 1, REPORT_FILE_READ_MAX)) {
        const QString p = QString::fromStdString(abs);
        QFile f(p);
        if (f.open(QIODevice::ReadOnly)) out.push_back({QFileInfo(p).fileName(), f.readAll()});
    }
    return out;
}

QByteArray reportBody(const ProblemReport& r, const QByteArray& boundary) {
    QByteArray out;
    auto field = [&](const char* name, const QString& value) {
        out += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value.toUtf8() + "\r\n";
    };
    auto file = [&](const char* name, const ReportFile& f, const QByteArray& type) {
        out += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"; filename=" + quoted(f.name) +
               "\r\nContent-Type: " + type + "\r\n\r\n";
        out += f.data;
        out += "\r\n";
    };
    field("description", r.description.trimmed());
    field("email", r.email.trimmed());
    field("version", r.version);
    field("os", r.os);
    field("kind", r.kind);
    for (const auto& f : r.screenshots) file("screenshots[]", f, imageType(f.name));
    for (const auto& f : r.attachments) file("attachments[]", f, "application/octet-stream");
    out += "--" + boundary + "--\r\n";
    return out;
}

QByteArray reportContentType(const QByteArray& boundary) { return "multipart/form-data; boundary=" + boundary; }

QByteArray newBoundary() {
    QByteArray b = "construe-";
    for (int i = 0; i < 4; ++i) b += QByteArray::number(QRandomGenerator::global()->generate(), 16).rightJustified(8, '0');
    return b;
}

QByteArray reportJson(const ProblemReport& r, const QDateTime& created) {
    QJsonArray shots, atts;
    for (const auto& f : r.screenshots) shots.append(f.name);
    for (const auto& f : r.attachments) atts.append(f.name);
    QJsonObject o{{"description", r.description.trimmed()},
                  {"email", r.email.trimmed()},
                  {"version", r.version},
                  {"os", r.os},
                  {"kind", r.kind},
                  {"created", created.toUTC().toString(Qt::ISODate)},
                  {"screenshots", shots},
                  {"attachments", atts}};
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

namespace {

const std::array<quint32, 256>& crcTable() {
    static const std::array<quint32, 256> t = [] {
        std::array<quint32, 256> a{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            a[i] = c;
        }
        return a;
    }();
    return t;
}
quint32 crc32(const QByteArray& d) {
    quint32 c = 0xFFFFFFFFu;
    for (const char ch : d) c = crcTable()[(c ^ quint8(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
void put16(QByteArray& b, quint16 v) { b.append(char(v & 0xFF)).append(char(v >> 8)); }
void put32(QByteArray& b, quint32 v) { put16(b, quint16(v & 0xFFFF)), put16(b, quint16(v >> 16)); }
quint16 get16(const QByteArray& b, qsizetype i) { return quint16(quint8(b[i]) | (quint8(b[i + 1]) << 8)); }
quint32 get32(const QByteArray& b, qsizetype i) { return quint32(get16(b, i)) | (quint32(get16(b, i + 2)) << 16); }

}

QByteArray reportZip(const ProblemReport& r, const QDateTime& created) {
    std::vector<ReportFile> entries{{"report.json", reportJson(r, created)}};
    for (const auto& f : r.screenshots) entries.push_back({"screenshots/" + f.name, f.data});
    for (const auto& f : r.attachments) entries.push_back({"attachments/" + f.name, f.data});
    const QDateTime t = created.toLocalTime();
    const quint16 dosTime = quint16((t.time().hour() << 11) | (t.time().minute() << 5) | (t.time().second() / 2));
    const quint16 dosDate = quint16(((std::max(1980, t.date().year()) - 1980) << 9) | (t.date().month() << 5) | t.date().day());
    QByteArray out, central;
    for (const auto& e : entries) {
        const QByteArray name = e.name.toUtf8();
        const quint32 crc = crc32(e.data), size = quint32(e.data.size()), offset = quint32(out.size());
        put32(out, 0x04034b50);
        put16(out, 20), put16(out, 0x0800), put16(out, 0), put16(out, dosTime), put16(out, dosDate);
        put32(out, crc), put32(out, size), put32(out, size);
        put16(out, quint16(name.size())), put16(out, 0);
        out += name;
        out += e.data;
        put32(central, 0x02014b50);
        put16(central, 20), put16(central, 20), put16(central, 0x0800), put16(central, 0), put16(central, dosTime), put16(central, dosDate);
        put32(central, crc), put32(central, size), put32(central, size);
        put16(central, quint16(name.size())), put16(central, 0), put16(central, 0), put16(central, 0), put16(central, 0);
        put32(central, 0), put32(central, offset);
        central += name;
    }
    const quint32 cdOffset = quint32(out.size()), cdSize = quint32(central.size());
    out += central;
    put32(out, 0x06054b50);
    put16(out, 0), put16(out, 0), put16(out, quint16(entries.size())), put16(out, quint16(entries.size()));
    put32(out, cdSize), put32(out, cdOffset), put16(out, 0);
    return out;
}

std::optional<std::vector<ReportFile>> readStoredZip(const QByteArray& zip) {
    std::vector<ReportFile> out;
    qsizetype i = 0;
    while (i + 30 <= zip.size() && get32(zip, i) == 0x04034b50) {
        if (get16(zip, i + 8) != 0) return std::nullopt;
        const quint32 crc = get32(zip, i + 14), size = get32(zip, i + 18);
        const quint16 nameLen = get16(zip, i + 26), extraLen = get16(zip, i + 28);
        const qsizetype data = i + 30 + nameLen + extraLen;
        if (data + qsizetype(size) > zip.size()) return std::nullopt;
        ReportFile f{QString::fromUtf8(zip.mid(i + 30, nameLen)), zip.mid(data, size)};
        if (crc32(f.data) != crc) return std::nullopt;
        out.push_back(std::move(f));
        i = data + size;
    }
    if (out.empty()) return std::nullopt;
    return out;
}

bool trustValid(const ReportTrust& t, const QDateTime& now) { return !t.token.isEmpty() && (!t.expires.isValid() || now < t.expires); }

ReportTrust loadReportTrust(const app_widgets::AppSettings& s) {
    ReportTrust t;
    t.token = s.record("report/trust");
    const QString end = s.record("report/trustExpires");
    if (end.isEmpty()) return t;
    t.expires = QDateTime::fromString(end, Qt::ISODate);
    t.expires = t.expires.isValid() ? t.expires.toUTC() : QDateTime::fromSecsSinceEpoch(0, QTimeZone::UTC);
    return t;
}

void saveReportTrust(app_widgets::AppSettings& s, const ReportTrust& t) {
    s.setRecord("report/trust", t.token);
    s.setRecord("report/trustExpires", !t.token.isEmpty() && t.expires.isValid() ? t.expires.toUTC().toString(Qt::ISODate) : QString());
}

namespace {

const QRegularExpression& trustTokenForm() {
    static const QRegularExpression re("^([0-9]{1,12})\\.([0-9a-f]{32})\\.([0-9a-f]{64})$");
    return re;
}

}

QString trustTokenInstallation(const QString& token) {
    const auto m = trustTokenForm().match(token.trimmed());
    return m.hasMatch() ? m.captured(2) : QString();
}

bool setReportTrustToken(app_widgets::AppSettings& s, const QString& token) {
    const auto m = trustTokenForm().match(token.trimmed());
    if (!m.hasMatch()) return false;
    const qint64 end = m.captured(1).toLongLong();
    ReportTrust t{token.trimmed(), end > 0 ? QDateTime::fromSecsSinceEpoch(end, QTimeZone::UTC) : QDateTime()};
    s.setRecord("report/installation", m.captured(2));
    saveReportTrust(s, t);
    return true;
}

ReportTrust trustOfReply(const ReportReply& r, const QDateTime& now) {
    if (r.trust.isEmpty()) return {};
    const auto m = trustTokenForm().match(r.trust);
    const bool endless = r.trustExpiresInSec <= 0 || r.trustExpiresInSec >= TRUST_PERPETUAL_SEC || (m.hasMatch() && m.captured(1).toLongLong() == 0);
    return {r.trust, endless ? QDateTime() : now.toUTC().addSecs(r.trustExpiresInSec)};
}

bool trustRefused(const ReportReply& r) {
    return r.kind == ReportReply::Kind::Refused && (r.error == "trust_invalid" || r.error == "captcha_required");
}

bool validInstallation(const QString& id) {
    static const QRegularExpression re("^[0-9a-f]{32}$");
    return re.match(id).hasMatch();
}

QString reportInstallation(app_widgets::AppSettings& s) {
    QString id = s.record("report/installation");
    if (validInstallation(id)) return id;
    id.clear();
    for (int i = 0; i < 4; ++i) id += QString::number(QRandomGenerator::system()->generate(), 16).rightJustified(8, '0');
    s.setRecord("report/installation", id);
    return id;
}

ReportReply parseReportReply(int httpStatus, const QByteArray& body, const QString& networkError) {
    ReportReply r;
    const QJsonDocument d = QJsonDocument::fromJson(body);
    const QString status = d.isObject() ? d.object().value("status").toString() : QString();
    if (status == "received" && httpStatus >= 200 && httpStatus < 300) {
        r.kind = ReportReply::Kind::Success;
        r.id = d.object().value("id").toString();
        r.trust = d.object().value("trust").toString();
        const QJsonValue ttl = d.object().value("trust_expires_in");
        if (ttl.isDouble() && ttl.toDouble() > 0) r.trustExpiresInSec = static_cast<int>(std::min(ttl.toDouble(), 1e9));
        return r;
    }
    if (status == "error") {
        r.kind = ReportReply::Kind::Refused;
        r.error = d.object().value("error").toString();
        r.message = d.object().value("message").toString();
        r.field = d.object().value("field").toString();
        r.file = d.object().value("file").toString();
        const QJsonValue limit = d.object().value("limit");
        if (limit.isDouble() && limit.toDouble() >= 0) r.limit = static_cast<qint64>(limit.toDouble());
        for (const QJsonValue& v : d.object().value("allowed").toArray())
            if (v.isString()) r.allowed << v.toString();
        return r;
    }
    r.kind = ReportReply::Kind::Offline;
    r.detail = !networkError.isEmpty() ? networkError : httpStatus > 0 ? "HTTP " + QString::number(httpStatus) : QString(txt("ui.report.noResponse"));
    return r;
}

CaptchaReply parseCaptchaReply(int httpStatus, const QByteArray& body, const QString& networkError) {
    CaptchaReply c;
    const QJsonDocument d = QJsonDocument::fromJson(body);
    const QJsonObject o = d.isObject() ? d.object() : QJsonObject();
    if (httpStatus >= 200 && httpStatus < 300) {
        const QString token = o.value("token").toString();
        const QByteArray png = QByteArray::fromBase64(o.value("image").toString().toLatin1());
        if (!token.isEmpty() && png.startsWith("\x89PNG\r\n\x1a\n")) {
            c.kind = CaptchaReply::Kind::Success;
            c.token = token;
            c.png = png;
            const QJsonValue ttl = o.value("expires_in");
            if (ttl.isDouble() && ttl.toDouble() > 0) c.expiresInSec = static_cast<int>(ttl.toDouble());
            return c;
        }
    }
    c.refusal = parseReportReply(httpStatus, o.value("status").toString() == "error" ? body : QByteArray(), networkError);
    if (c.refusal.kind == ReportReply::Kind::Refused) {
        c.kind = CaptchaReply::Kind::Refused;
    } else {
        c.kind = CaptchaReply::Kind::Offline;
        c.refusal.kind = ReportReply::Kind::Offline;
    }
    return c;
}

QString captchaFailureText(const CaptchaReply& c) {
    return text("ui.report.captchaFailed",
                {{"detail", c.kind == CaptchaReply::Kind::Refused ? reportErrorText(c.refusal) : c.refusal.detail}});
}

namespace {

QString reportFieldLabel(const QString& field) {
    if (field == "description") return text("ui.report.problemDescription");
    if (field == "email") return text("ui.report.eMailForReply");
    if (field == "screenshots") return text("ui.report.screenshots");
    return field;
}

qint64 knownLengthLimit(const QString& field) {
    if (field == "description") return 20000;
    if (field == "email") return 254;
    if (field == "kind") return 20;
    return 200;
}

}

QString reportErrorText(const ReportReply& r) {
    const QString& code = r.error;
    auto fieldFromCode = [&](const char* prefix) { return r.field.isEmpty() ? code.mid(int(qstrlen(prefix))) : r.field; };
    auto num = [](qint64 v) { return QString::number(v); };
    if (code.startsWith("missing_") && code.size() > 8)
        return text("ui.report.err.missingField", {{"field", reportFieldLabel(fieldFromCode("missing_"))}});
    if (code.startsWith("too_long_") && code.size() > 9) {
        const QString field = fieldFromCode("too_long_");
        return text("ui.report.err.tooLong",
                    {{"field", reportFieldLabel(field)}, {"limit", num(r.limit >= 0 ? r.limit : knownLengthLimit(field))}});
    }
    if (code == "too_large")
        return text("ui.report.err.tooLarge", {{"limit", num((r.limit >= 0 ? r.limit : REPORT_MAX_BYTES) / (1024 * 1024))}});
    if (code == "rate_limited")
        return r.limit >= 0 ? text("ui.report.err.rateLimited", {{"limit", num(r.limit)}}) : text("ui.report.err.rateLimitedNoLimit");
    if (code == "captcha_rate_limited")
        return r.limit >= 0 ? text("ui.report.err.captchaRateLimited", {{"limit", num(r.limit)}})
                            : text("ui.report.err.captchaRateLimitedNoLimit");
    static const std::map<QString, const char*> plain = {
        {"bad_content_type", "ui.report.err.badContentType"}, {"length_required", "ui.report.err.lengthRequired"},
        {"bad_length", "ui.report.err.badLength"}, {"bad_multipart", "ui.report.err.badMultipart"},
        {"bad_email", "ui.report.err.badEmail"}, {"bad_kind", "ui.report.err.badKind"},
        {"not_found", "ui.report.err.notFound"}, {"internal_error", "ui.report.err.internal"},
        {"unavailable", "ui.report.err.unavailable"}, {"captcha_required", "ui.report.err.captchaRequired"},
        {"captcha_wrong", "ui.report.err.captchaWrong"}, {"captcha_expired", "ui.report.err.captchaExpired"},
        {"captcha_used", "ui.report.err.captchaUsed"}, {"trust_invalid", "ui.report.err.trustInvalid"}};
    if (auto it = plain.find(code); it != plain.end()) return text(it->second);
    if (!r.field.isEmpty()) {
        static const std::map<QString, const char*> withField = {
            {"duplicate_field", "ui.report.err.duplicateField"}, {"bad_field", "ui.report.err.badField"},
            {"bad_file", "ui.report.err.badFile"}};
        if (auto it = withField.find(code); it != withField.end()) return text(it->second, {{"field", reportFieldLabel(r.field)}});
        if (code == "too_many_files")
            return text("ui.report.err.tooManyFiles",
                        {{"field", reportFieldLabel(r.field)}, {"limit", num(r.limit >= 0 ? r.limit : REPORT_MAX_FILES)}});
    }
    if (!r.file.isEmpty()) {
        if (code == "bad_screenshot") return text("ui.report.err.badScreenshot", {{"file", r.file}});
        if (code == "bad_attachment" && !r.allowed.isEmpty())
            return text("ui.report.err.badAttachment", {{"file", r.file}, {"allowed", r.allowed.join(", ")}});
    }
    if (r.message.isEmpty()) return text("ui.report.err.unknownCode", {{"code", code}});
    return text("ui.report.err.unknown", {{"code", code}, {"detail", r.message}});
}

QString crashDir(const QString& dataDir) { return dataDir + "/crash"; }
QString crashMarkerPath(const QString& dataDir) { return crashDir(dataDir) + "/crash.json"; }
QString crashDumpPath(const QString& dataDir) { return crashDir(dataDir) + "/crash.dmp"; }

QByteArray crashMarkerText(qint64 pid, const QDateTime& started, bool dump) {
    return "{\"pid\": " + QByteArray::number(pid) + ", \"started\": \"" + started.toUTC().toString(Qt::ISODate).toLatin1() +
           "\", \"dump\": " + (dump ? "true" : "false") + "}\n";
}

QString failureMarkerPath(const QString& dataDir, const QString& kind, qint64 pid, int n) {
    return crashDir(dataDir) + "/" + kind + "-" + QString::number(pid) + (n > 0 ? "-" + QString::number(n) : QString()) + ".json";
}

QString failureDumpPath(const QString& markerPath) {
    QString base = markerPath;
    if (base.endsWith(".json")) base.chop(5);
#ifdef _WIN32
    return base + ".dmp";
#else
    return base + ".txt";
#endif
}

QByteArray failureMarkerText(const CrashMarker& m) {
    QJsonObject o{{"pid", double(m.pid)}, {"started", m.started}, {"dump", m.dump}};
    if (m.kind != "crash") o["kind"] = m.kind;
    if (!m.text.isEmpty()) o["text"] = m.text;
    if (!m.version.isEmpty()) o["version"] = m.version;
    if (!m.args.isEmpty()) o["args"] = QJsonArray::fromStringList(m.args);
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n";
}

bool writeCrashMarker(const QString& dataDir, const CrashMarker& m) {
    CrashMarker c = m;
    c.file.clear();
    return writeFailureMarker(dataDir, c);
}

bool writeFailureMarker(const QString& dataDir, const CrashMarker& m) {
    if (dataDir.isEmpty()) return false;
    if (!QDir().mkpath(crashDir(dataDir))) return false;
    QFile f(m.file.isEmpty() ? crashMarkerPath(dataDir) : m.file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(failureMarkerText(m)) > 0;
}

namespace {

std::optional<CrashMarker> readMarkerFile(const QString& path, const QString& legacyDump) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!d.isObject() || !d.object().value("pid").isDouble()) return std::nullopt;
    const QJsonObject o = d.object();
    CrashMarker m;
    m.pid = qint64(o.value("pid").toDouble());
    m.started = o.value("started").toString();
    m.kind = o.value("kind").toString("crash");
    m.text = o.value("text").toString();
    m.version = o.value("version").toString();
    for (const auto& a : o.value("args").toArray()) m.args << a.toString();
    m.file = path;
    const QString dump = legacyDump.isEmpty() ? failureDumpPath(path) : legacyDump;
    m.dump = o.value("dump").toBool() && QFileInfo::exists(dump);
    if (m.dump) m.dumpFile = dump;
    return m;
}

}

std::vector<CrashMarker> readCrashMarkers(const QString& dataDir) {
    std::vector<CrashMarker> out;
    if (dataDir.isEmpty()) return out;
    const QDir dir(crashDir(dataDir));
    QStringList names = dir.entryList({"*.json"}, QDir::Files, QDir::Name);
    names.removeAll("crash.json");
    if (QFileInfo::exists(crashMarkerPath(dataDir))) names.prepend("crash.json");
    for (const QString& n : names) {
        const QString path = dir.filePath(n);
        const bool legacy = n == "crash.json";
        if (auto m = readMarkerFile(path, legacy ? crashDumpPath(dataDir) : QString())) {
            out.push_back(*m);
        } else if (legacy) {
            clearCrashReport(dataDir);
        } else {
            QFile::remove(path);
            QFile::remove(failureDumpPath(path));
        }
    }
    return out;
}

std::optional<CrashMarker> readCrashMarker(const QString& dataDir) {
    auto all = readCrashMarkers(dataDir);
    if (all.empty()) return std::nullopt;
    return all.front();
}

void clearCrashReport(const QString& dataDir) {
    if (dataDir.isEmpty()) return;
    QFile::remove(crashMarkerPath(dataDir));
    QFile::remove(crashDumpPath(dataDir));
}

void clearCrashMarker(const CrashMarker& m) {
    if (!m.file.isEmpty()) QFile::remove(m.file);
    if (!m.dumpFile.isEmpty()) QFile::remove(m.dumpFile);
    if (QFileInfo(m.file).fileName() == "crash.json") QFile::remove(QFileInfo(m.file).absolutePath() + "/crash.dmp");
}

namespace {

constexpr const char* SENT_SUFFIX = ".sent";

QJsonObject agentJson(const FailureAgent& a) {
    QJsonObject o{{"client", a.client}, {"command", a.command}, {"time", a.time}};
    if (!a.clientId.isEmpty()) o["clientId"] = a.clientId;
    if (!a.bridgeSession.isEmpty()) o["bridgeSession"] = a.bridgeSession;
    if (!a.package.isEmpty()) o["package"] = QJsonArray::fromStringList(a.package);
    return o;
}

}

QByteArray agentFailureMarkerText(const CrashMarker& m, const FailureAgent& a) {
    QJsonObject o = QJsonDocument::fromJson(failureMarkerText(m)).object();
    o["agent"] = agentJson(a);
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n";
}

std::optional<FailureAgent> failureAgent(const CrashMarker& m) {
    if (m.file.isEmpty()) return std::nullopt;
    QFile f(m.file);
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    const QJsonValue v = QJsonDocument::fromJson(f.readAll()).object().value("agent");
    if (!v.isObject()) return std::nullopt;
    const QJsonObject o = v.toObject();
    FailureAgent a;
    a.client = o.value("client").toString();
    a.clientId = o.value("clientId").toString();
    a.bridgeSession = o.value("bridgeSession").toString();
    a.command = o.value("command").toString();
    for (const auto& p : o.value("package").toArray()) a.package << p.toString();
    a.time = o.value("time").toString();
    return a;
}

bool failureForPerson(const CrashMarker& m, const QDateTime& now, qint64* waitMs) {
    const auto a = failureAgent(m);
    if (!a) return true;
    const QDateTime at = QDateTime::fromString(a->time, Qt::ISODateWithMs);
    const qint64 left = qint64(AGENT_REPORT_WAIT_S) * 1000 - (at.isValid() ? at.msecsTo(now) : 0);
    if (left <= 0) return true;
    if (waitMs) *waitMs = left;
    return false;
}

std::optional<CrashMarker> personFailureMarker(const QString& dataDir, const QDateTime& now) {
    for (const auto& m : readCrashMarkers(dataDir))
        if (failureForPerson(m, now)) return m;
    return std::nullopt;
}

bool writeAgentReportSent(const CrashMarker& m, const QString& id) {
    if (m.file.isEmpty()) return false;
    QFile f(m.file + SENT_SUFFIX);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(QJsonDocument(QJsonObject{{"marker", m.file}, {"id", id}}).toJson(QJsonDocument::Compact) + "\n") > 0;
}

std::vector<AgentReportSent> takeAgentReportsSent(const QString& dataDir) {
    std::vector<AgentReportSent> out;
    if (dataDir.isEmpty()) return out;
    const QDir dir(crashDir(dataDir));
    for (const QString& n : dir.entryList({QString("*") + SENT_SUFFIX}, QDir::Files, QDir::Name)) {
        const QString path = dir.filePath(n);
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
            if (!o.value("id").toString().isEmpty()) out.push_back({o.value("marker").toString(), o.value("id").toString()});
        }
        QFile::remove(path);
    }
    return out;
}

}
