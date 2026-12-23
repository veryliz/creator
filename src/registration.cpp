#include "registration.h"
#include "project.h"
#include <openssl/pem.h>
#include <openssl/x509v3.h>

namespace {
QString localDir() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation); }
QByteArray read(const QString &file, int max) {
    QFile f(file);
    if (!f.open(QFile::ReadOnly) || f.size() > max)
        return {};
    return f.read(max);
}
using Cert = std::unique_ptr<X509, decltype(&X509_free)>;
Cert parse(const QByteArray &pem) {
    std::unique_ptr<BIO, decltype(&BIO_free)> input(BIO_new_mem_buf(pem.constData(), pem.size()), BIO_free);
    return Cert(input ? PEM_read_bio_X509(input.get(), nullptr, nullptr, nullptr) : nullptr, X509_free);
}
qint64 seconds(const ASN1_TIME *value) {
    std::tm t{};
    require(ASN1_TIME_to_tm(value, &t) == 1, "Invalid certificate time.");
    return QDateTime(QDate(1900 + t.tm_year, 1 + t.tm_mon, t.tm_mday), QTime(t.tm_hour, t.tm_min, t.tm_sec),
                     QTimeZone::UTC)
        .toSecsSinceEpoch();
}
QString verify(QString email, const QByteArray &pem, QDateTime at) {
    email = email.trimmed().normalized(QString::NormalizationForm_C).toCaseFolded();
    auto issuer = parse(read(":/issuer.pem", 16384));
    auto leaf = parse(pem);
    require(issuer && leaf && at.isValid(), "Invalid registration file.");
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int size = 0;
    require(X509_digest(issuer.get(), EVP_sha256(), hash, &size) == 1 &&
                QByteArray(reinterpret_cast<char *>(hash), size).toHex() ==
                    "f085d5a4d1c42c263ebb1ae169ee0e9c9717caf430b4e159192061defa06c65e",
            "Unexpected issuer.");
    auto *pub = X509_get0_pubkey(issuer.get());
    require(pub && EVP_PKEY_is_a(pub, "ED25519") && X509_check_ca(issuer.get()) > 0 &&
                !X509_check_ca(leaf.get()) &&
                X509_NAME_cmp(X509_get_subject_name(issuer.get()), X509_get_issuer_name(leaf.get())) == 0 &&
                X509_verify(leaf.get(), pub) == 1,
            "Invalid certificate signature.");
    auto start = seconds(X509_get0_notBefore(leaf.get())), end = seconds(X509_get0_notAfter(leaf.get()));
    require(end - start == 5 * 86400 && start >= seconds(X509_get0_notBefore(issuer.get())) &&
                end <= seconds(X509_get0_notAfter(issuer.get())),
            "Invalid certificate dates.");
    require(at.toSecsSinceEpoch() >= start && at.toSecsSinceEpoch() < end,
            "Register within five days of certificate creation.");
    std::unique_ptr<BIGNUM, decltype(&BN_free)> bn(
        ASN1_INTEGER_to_BN(X509_get_serialNumber(leaf.get()), nullptr), BN_free);
    require(bool(bn), "Invalid certificate number.");
    char *decimal = BN_bn2dec(bn.get());
    require(decimal != nullptr, "Invalid certificate number.");
    QByteArray serial(decimal);
    OPENSSL_free(decimal);
    auto digest = QCryptographicHash::hash("Cutfield/MP4/v1|" + serial + "|" + email.toUtf8(),
                                           QCryptographicHash::Sha256)
                      .toHex();
    std::unique_ptr<GENERAL_NAMES, decltype(&GENERAL_NAMES_free)> names(
        static_cast<GENERAL_NAMES *>(X509_get_ext_d2i(leaf.get(), NID_subject_alt_name, nullptr, nullptr)),
        GENERAL_NAMES_free);
    require(names && sk_GENERAL_NAME_num(names.get()) == 1, "Missing email binding.");
    auto *name = sk_GENERAL_NAME_value(names.get(), 0);
    require(name && name->type == GEN_URI, "Invalid email binding.");
    auto *uri = name->d.uniformResourceIdentifier;
    require(QByteArray(reinterpret_cast<const char *>(ASN1_STRING_get0_data(uri)),
                       ASN1_STRING_length(uri)) == "urn:cutfield:mp4:v1:" + digest,
            "The email does not match the certificate.");
    return email;
}
} // namespace
QString registeredEmail() {
    const QDir root(localDir() + "/..");
    // Earlier editions are read-only. New registrations stay in this app's own folder.
    for (const auto &dir : {localDir(), root.filePath("status402.io Native"), root.filePath("status402.io"), root.filePath("Cutfield")}) {
        QString file = QDir::cleanPath(dir + "/registration.json");
        auto record = QJsonDocument::fromJson(read(file, 32768)).object();
        if (record.isEmpty())
            continue;
        auto at = record.contains("activated_at")
                      ? QDateTime::fromString(record["activated_at"].toString(), Qt::ISODateWithMs)
                      : QFileInfo(file).lastModified().toUTC();
        try {
            return verify(record["email"].toString(), record["certificate"].toString().toLatin1(), at);
        } catch (const std::exception &) {
        }
    }
    return {};
}
void activate(QString email, QString file) {
    auto pem = read(file, 16384);
    auto now = QDateTime::currentDateTimeUtc();
    auto normalized = verify(email, pem, now);
    auto bytes = QJsonDocument(QJsonObject{{"email", normalized},
                                           {"activated_at", now.toString(Qt::ISODateWithMs)},
                                           {"certificate", QString::fromLatin1(pem)}})
                     .toJson();
    QDir().mkpath(localDir());
    QSaveFile out(localDir() + "/registration.json");
    require(out.open(QFile::WriteOnly) &&
                out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
                out.write(bytes) == bytes.size() && out.commit(),
            "Unable to save registration.");
}
