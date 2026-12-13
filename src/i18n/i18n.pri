# build
isEmpty(LRELEASE):LRELEASE = lrelease

QMS_SRC_DIR = $$SRC_DIR/i18n
qms.depends = $$QMS_SRC_DIR/*.ts

unix:QMS_DEST_DIR = $$PROJECT_DIR/i18n
mac:QMS_DEST_DIR = $$PROJECT_DIR/$${APP_NAME}.app/Contents/MacOS/i18n
win32:QMS_DEST_DIR = $$PROJECT_DIR/i18n

mkpath($$QMS_DEST_DIR) # qmake builtin: works on every platform/shell

# at qmake time: every translation, all at once
qms.commands = $$LRELEASE $$qms.depends && \
               $$QMAKE_MOVE $$fixSlashes($$QMS_SRC_DIR/*.qm) $$fixSlashes($$QMS_DEST_DIR)
system($$qms.commands)

# at build time: one rule per language, writing its .qm straight into place. (One
# shared "build all, then move" rule for every .qm ran once per file under make -j,
# and the copies collided when several .ts files had changed.)
for(ts, $$list($$files($$QMS_SRC_DIR/*.ts))) {
    lang = $$replace($$list($$basename(ts)), \\.ts$, )
    qm = $$QMS_DEST_DIR/$${lang}.qm
    qm_$${lang}.target = $$qm
    qm_$${lang}.depends = $$ts
    # create the destination too: the .app may have been deleted since qmake ran
    qm_$${lang}.commands = $$sprintf($$QMAKE_MKDIR_CMD, $$shell_path($$QMS_DEST_DIR)) && \
                           $$LRELEASE -silent $$shell_path($$ts) -qm $$shell_path($$qm)
    QMAKE_EXTRA_TARGETS += qm_$${lang}
    PRE_TARGETDEPS += $$qm
}


# install
unix:!mac {
    translations.files = ../i18n/*
    translations.path = $$PREFIX/share/$$APP_NAME/i18n
    INSTALLS += translations
}

# to sync *.ts with sources:
# $ lupdate -locations relative src -ts src/i18n/*.ts
