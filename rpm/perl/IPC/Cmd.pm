# Minimal stand-in for Perl's IPC::Cmd, which the Sailfish SDK's Perl lacks.
# OpenSSL 3's Configure only needs can_run() from it, to look for tools on PATH.
package IPC::Cmd;
use strict;
use warnings;
use File::Spec;
use Exporter 'import';
our @EXPORT_OK = qw(can_run);
our $VERSION = '0.01';

sub can_run {
    my ($cmd) = @_;
    return $cmd if File::Spec->file_name_is_absolute($cmd) && -x $cmd && !-d $cmd;
    for my $dir (split /:/, $ENV{PATH} || '') {
        my $path = File::Spec->catfile($dir, $cmd);
        return $path if -x $path && !-d $path;
    }
    return;
}

1;
