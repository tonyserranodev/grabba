#pragma once
#include <QString>

#include <cstdio>

struct CliOptions {
    enum Mode { Gui, Help, Version, SkillInstall, Download };
    Mode mode = Gui;
    QString url;
    QString name;
    QString format = QStringLiteral("audio-wav");
    bool json = false;
    // Non-empty when the arguments are invalid: a usage error.
    QString error;
};

CliOptions parseCli(int argc, char *argv[]);
void printHelp(FILE *stream = stdout);
int runDownload(const CliOptions &options);
int installSkill();
