// SPDX-License-Identifier: MIT
#include "catalog/Catalog.h"

#include "core/FileUtil.h"

#include <QDir>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <array>

namespace aam {
namespace {

constexpr std::array kTypeNames = {
    std::pair{ProductType::Cli, "cli"},     std::pair{ProductType::Desktop, "desktop"},
    std::pair{ProductType::Sdk, "sdk"},     std::pair{ProductType::Api, "api"},
    std::pair{ProductType::Web, "web"},     std::pair{ProductType::Model, "model"},
    std::pair{ProductType::Framework, "framework"},
};

/// Package names reach a command line: accept registry syntax only (never a URL or an option).
bool isValidPackage(InstallKind kind, const QString& name) {
    static const QRegularExpression npm(QStringLiteral("\\A(?:@[a-z0-9][a-z0-9._-]*/)?[a-z0-9][a-z0-9._-]*\\z"));
    static const QRegularExpression pypi(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9._-]*\\z"));
    return (kind == InstallKind::Npm ? npm : pypi).match(name).hasMatch();
}

bool isSafeRelative(const QString& path) {
    return !QDir::isAbsolutePath(path) && !path.split(u'/').contains(QStringLiteral(".."));
}

std::unexpected<Error> invalid(const QString& where, const QString& why) {
    return fail(ErrorCode::Parse, QStringLiteral("Invalid catalog entry"), where + ": " + why);
}

Result<Product> parseProduct(const QJsonObject& o, const QString& providerId) {
    static const QRegularExpression idPattern(QStringLiteral("\\A[a-z0-9][a-z0-9-]*\\z"));
    Product p;
    p.id = o.value("id").toString();
    p.providerId = providerId;
    if (!idPattern.match(p.id).hasMatch())
        return invalid(providerId, QStringLiteral("bad product id '%1'").arg(p.id));
    p.name = o.value("name").toString();
    if (p.name.isEmpty())
        return invalid(p.id, QStringLiteral("missing name"));
    const QString type = o.value("type").toString();
    const auto found = std::ranges::find_if(kTypeNames, [&](const auto& e) { return type == QLatin1String(e.second); });
    if (found == kTypeNames.end())
        return invalid(p.id, QStringLiteral("unknown type '%1'").arg(type));
    p.type = found->first;
    p.description = o.value("description").toString();
    p.homepage = o.value("homepage").toString();
    p.documentation = o.value("documentation").toString();
    p.changelogUrl = o.value("changelog").toString();
    for (const QString& url : {p.homepage, p.documentation, p.changelogUrl})
        if (!url.isEmpty() && !url.startsWith(QStringLiteral("https://")))
            return invalid(p.id, QStringLiteral("URL is not HTTPS: %1").arg(url));

    const QJsonObject install = o.value("install").toObject();
    const QString kind = install.value("kind").toString(QStringLiteral("none"));
    if (kind != u"none" && kind != u"npm" && kind != u"pypi")
        return invalid(p.id, QStringLiteral("unknown install kind '%1'").arg(kind));
    p.install.kind = kind == u"npm" ? InstallKind::Npm : kind == u"pypi" ? InstallKind::Pypi : InstallKind::None;
    p.install.package = install.value("package").toString();
    p.install.binary = install.value("binary").toString();
    p.install.minNode = install.value("minNode").toString();
    p.install.python = install.value("python").toString();
    p.install.minPython = install.value("minPython").toString();
    p.install.maxPython = install.value("maxPython").toString();
    p.install.note = install.value("note").toString();
    if (p.isInstallable() && !isValidPackage(p.install.kind, p.install.package))
        return invalid(p.id, QStringLiteral("bad package name '%1'").arg(p.install.package));
    if (p.install.binary.contains(u'/'))
        return invalid(p.id, QStringLiteral("binary must be a plain command name"));

    const QJsonObject auth = o.value("auth").toObject();
    p.auth = {toStringList(auth.value("methods")), toStringList(auth.value("apiKeyEnv")),
              toStringList(auth.value("login")), auth.value("keyUrl").toString(),
              auth.value("testUrl").toString(), auth.value("testHeader").toString("Authorization"),
              auth.value("testValue").toString("Bearer {key}")};
    if (!p.auth.testUrl.isEmpty() && !p.auth.testUrl.startsWith(QStringLiteral("https://")))
        return invalid(p.id, QStringLiteral("key verification must use HTTPS"));

    const QJsonObject files = o.value("files").toObject();
    const auto file = [&](const char* key) { return files.value(QLatin1String(key)).toString(); };
    p.files = {file("home"), file("homeEnv"), file("userInstructions"), file("projectInstructions"),
               file("userSkills"), file("projectSkills"), file("userCommands"), file("projectCommands"),
               file("userAgents"), file("projectAgents"), file("userSettings"), file("projectSettings"),
               file("userMcp"), file("projectMcp"), file("mcpKey")};
    for (const QJsonValue& value : files)
        if (!isSafeRelative(value.toString()))
            return invalid(p.id, QStringLiteral("unsafe path '%1'").arg(value.toString()));

    const QJsonObject hooks = o.value("hooks").toObject();
    p.hooks = {hooks.value("dialect").toString(), hooks.value("userFile").toString(),
               hooks.value("projectFile").toString(), toStringList(hooks.value("events")),
               hooks.value("timeoutUnitMs").toInt(1000)};
    const QJsonObject sessions = o.value("sessions").toObject();
    p.sessions = {sessions.value("format").toString(), sessions.value("directory").toString(),
                  toStringList(sessions.value("resume")), toStringList(sessions.value("fork")),
                  toStringList(sessions.value("web")), sessions.value("webUrl").toString()};
    for (const QString& path : {p.hooks.userFile, p.hooks.projectFile, p.sessions.directory})
        if (!isSafeRelative(path))
            return invalid(p.id, QStringLiteral("unsafe path '%1'").arg(path));
    const QJsonObject backup = o.value("backup").toObject();
    for (auto it = backup.begin(); it != backup.end(); ++it) {
        p.backup.insert(it.key(), toStringList(it.value()));
        for (const QString& path : p.backup[it.key()])
            if (!isSafeRelative(path) || p.files.home.isEmpty() || !path.startsWith(p.files.home + u'/'))
                return invalid(p.id, QStringLiteral("unsafe path '%1'").arg(path));
    }
    return p;
}

} // namespace

QString toString(ProductType type) {
    for (const auto& [value, name] : kTypeNames)
        if (value == type)
            return QLatin1String(name);
    return {};
}

Result<Provider> Catalog::parseProvider(const QJsonObject& object) {
    Provider provider;
    provider.id = object.value("id").toString();
    provider.name = object.value("name").toString();
    provider.website = object.value("website").toString();
    provider.logo = object.value("logo").toString(provider.id + ".svg");
    provider.specialties = object.value("specialties").toString();
    if (provider.id.isEmpty() || provider.name.isEmpty())
        return invalid(provider.id, QStringLiteral("missing provider id or name"));
    if (provider.logo.contains(u'/'))
        return invalid(provider.id, QStringLiteral("logo must be a file name"));
    for (const QJsonValue& value : object.value("products").toArray()) {
        auto product = parseProduct(value.toObject(), provider.id);
        if (!product)
            return std::unexpected(product.error());
        provider.products.push_back(std::move(*product));
    }
    if (provider.products.empty())
        return invalid(provider.id, QStringLiteral("no product"));
    return provider;
}

Result<Catalog> Catalog::load(const QString& directory) {
    const QStringList names = QDir(directory).entryList({"*.json"}, QDir::Files, QDir::Name);
    if (names.isEmpty())
        return fail(ErrorCode::NotFound, QStringLiteral("The product catalog is missing"), directory,
                    QStringLiteral("Reinstall the application"));
    Catalog catalog;
    QSet<QString> ids;
    for (const QString& name : names) {
        const auto object = readJsonObject(directory + u'/' + name);
        if (!object)
            return std::unexpected(object.error());
        auto provider = parseProvider(*object);
        if (!provider)
            return std::unexpected(provider.error());
        for (const Product& product : provider->products) {
            if (ids.contains(product.id))
                return invalid(name, QStringLiteral("duplicate product id '%1'").arg(product.id));
            ids.insert(product.id);
        }
        catalog.m_providers.push_back(std::move(*provider));
    }
    std::ranges::sort(catalog.m_providers, [](const Provider& a, const Provider& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return catalog;
}

const Provider* Catalog::provider(const QString& id) const {
    const auto it = std::ranges::find(m_providers, id, &Provider::id);
    return it == m_providers.end() ? nullptr : &*it;
}

const Product* Catalog::product(const QString& id) const {
    for (const Provider& provider : m_providers)
        if (const auto it = std::ranges::find(provider.products, id, &Product::id); it != provider.products.end())
            return &*it;
    return nullptr;
}

std::vector<const Product*> Catalog::agents() const {
    std::vector<const Product*> result;
    for (const Provider& provider : m_providers)
        for (const Product& product : provider.products)
            if (product.isAgent())
                result.push_back(&product);
    return result;
}

std::vector<const Product*> Catalog::installable() const {
    std::vector<const Product*> result;
    for (const Provider& provider : m_providers)
        for (const Product& product : provider.products)
            if (product.isInstallable())
                result.push_back(&product);
    return result;
}

std::vector<const Product*> Catalog::detectable() const {
    std::vector<const Product*> result;
    for (const Provider& provider : m_providers)
        for (const Product& product : provider.products)
            if (product.isInstallable() || !product.install.binary.isEmpty())
                result.push_back(&product);
    return result;
}

} // namespace aam
