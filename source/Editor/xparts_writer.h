#ifndef XPARTS_WRITER_H
#define XPARTS_WRITER_H
#pragma once

// Reading, writing and checking a parts file as text, for the model editor's commands (PartsEdit, PartsText, PartsCheck, the graph).
// Until 2026-12-30 this file also held the job of the "Words" tab, which started a writer program from inside the editor. That tab
// is gone (Tomas: xLION must not depend on one AI; a person asks in the chat of their own AI, and that AI works through the editor's
// command line). The file keeps its name so that the history stays readable.
//
// Needs xparts.h included before it, after xtextfile (xraw3d.h brings it): the reader's Load is only there then.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <algorithm>

namespace xparts_writer
{
    inline std::string ReadAll( const std::filesystem::path& P ) noexcept
    {
        std::ifstream In( P, std::ios::binary );
        return std::string( ( std::istreambuf_iterator<char>( In ) ), std::istreambuf_iterator<char>() );
    }

    inline bool WriteAll( const std::filesystem::path& P, const std::string& Text ) noexcept
    {
        std::ofstream Out( P, std::ios::binary | std::ios::trunc );
        Out.write( Text.data(), std::streamsize( Text.size() ) );
        return bool( Out );
    }

    // The checker's answer for a file on disk: empty when it is good, else what to correct, one thing a line
    inline std::string Check( const std::filesystem::path& File ) noexcept
    {
        xparts::source S;
        if( const std::string E = xparts::Load( S, File.wstring() ); !E.empty() ) return "the file could not be read: " + E;
        std::string Words;
        for( auto& E : xparts::Evaluate( S ).m_Errors ) Words += "- " + E + "\n";
        return Words;
    }

    // What the checker says besides, about a file that is good or not: warnings (worth correcting, the file is accepted with them)
    // and remarks (nothing to do), one a line. Three weights: errors stop a file, warnings ask once, remarks only tell.
    inline std::string Notes( const std::filesystem::path& File, bool& bWarnings ) noexcept
    {
        xparts::source S; bWarnings = false;
        if( !xparts::Load( S, File.wstring() ).empty() ) return {};
        const auto M = xparts::Evaluate( S );
        std::string Words;
        for( auto& E : M.m_Warnings ) { Words += "- warning: " + E + "\n"; bWarnings = true; }
        for( auto& E : M.m_Remarks )  Words += "- remark: " + E + "\n";
        return Words;
    }
}
#endif
