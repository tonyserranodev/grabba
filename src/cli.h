#pragma once
#include <QString>

struct CliOptions {
    enum Mode { Gui, Help, Version, SkillInstall, Download };
    Mode mode = Gui;
    QString url;
    QString name;
    bool json = false;
    // Non-empty when the arguments are invalid: a usage error.
    QString error;
};

CliOptions parseCli(int argc, char *argv[]);
void printHelp();
int runDownload(const CliOptions &options);
int installSkill();
