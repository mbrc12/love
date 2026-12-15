#pragma once

// Package a game using the web runtime embedded in the desktop executable.
int buildWebGame(int argc, char **argv);

// Package a game to a temporary directory, serve it on a free localhost port,
// and print the URL. The process runs until interrupted.
int serveWebGame(int argc, char **argv);
