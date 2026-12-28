XScript include files shipped with XScript Studio.

This folder is the "$(APPDIR)/include" include folder that every new project has.
A script can include any file in here by name, for example:

    #include "lib.example.xs"

Put shared include files here. Projects that were created before this folder existed can add it
on the Compile tab (Include folders -> Add folder...).
