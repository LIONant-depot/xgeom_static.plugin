#ifndef XPARTS_WRITER_H
#define XPARTS_WRITER_H
#pragma once

// A model from words: the job behind the model editor's "Words" tab. Built as the Kimodo tab's job is (xanim_package_kimodo.h):
// an outside program does the work, the editor never waits on it, the result lies in a temp folder and previews, and nothing
// reaches the assets before Accept. Design: xLION_Docs areas/art/plans/model_from_words_design_2026-12-29.md.
//
// What differs from Kimodo: a checker stands between the writer and the preview. A round is: the request goes to the writer's
// standard input (the format page, the sentence, the file as it stands when one is open, and from round 2 on the last answer
// with what the checker said about it), the writer's standard output is the answer, the parts reader checks it. Good: it
// previews. Not good: the next round, up to settings::m_Rounds. The writer is any command (settings::m_Command, else the
// environment's XLION_PARTS_WRITER): text in, text out. It is handed nothing else of the project.
//
// Needs xparts.h included before it, after xtextfile (xraw3d.h brings it): the reader's Load is only there then. Windows only, as the Kimodo job is.

#include <windows.h>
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
    struct settings
    {
        std::wstring    m_Command        = {};      // the writer: a command line. Empty: the environment's XLION_PARTS_WRITER
        int             m_Rounds         = 5;       // how often the writer may try before the job gives up
        float           m_TimeoutSeconds = 180;     // how long one round may take
    };

    inline std::wstring EnvW( const wchar_t* pName ) noexcept
    {
        wchar_t* p = nullptr; std::size_t n = 0; std::wstring V;
        if( _wdupenv_s( &p, &n, pName ) == 0 && p ) V = p;
        std::free( p );
        return V;
    }

    inline std::wstring WriterOf( const settings& S ) noexcept { return S.m_Command.empty() ? EnvW( L"XLION_PARTS_WRITER" ) : S.m_Command; }

    // What stops Generate, in words for the tab's amber line (nullptr: nothing does)
    inline const char* WhyNot( const settings& S ) noexcept
    {
        if( WriterOf( S ).empty() ) return "no writer is set: PartsWriterSettings -Command \"...\", or the environment's XLION_PARTS_WRITER (a command that reads the request and writes the file's text)";
        return nullptr;
    }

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

    // The parts file inside an answer: from its first record to its end, without a code fence or words round it. Empty: there is none.
    inline std::string FileIn( const std::string& Answer ) noexcept
    {
        auto i = Answer.find( "[ Parts" ); if( i == std::string::npos ) i = Answer.find( "[Parts" );
        if( i == std::string::npos ) return {};
        std::string T = Answer.substr( i );
        if( const auto f = T.find( "```" ); f != std::string::npos ) T.resize( f );
        std::erase( T, '\r' );                // line ends as our own files have them, whatever the writer's program made of them
        while( !T.empty() && ( T.back() == ' ' || T.back() == '\n' || T.back() == '\t' ) ) T.pop_back();
        return T + "\n";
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

    struct job
    {
        enum class state { idle, writing, preview, failed, cancelled };

        state           m_State   = state::idle;
        settings        m_Settings;
        int             m_Round   = 0;
        double          m_Start   = 0, m_RoundStart = 0;
        std::wstring    m_Dir;                      // this job's own folder under the temp folder it was given
        std::string     m_Page, m_Sentence, m_Current;
        std::string     m_Answer, m_Words;          // the last answer's file text, and what the checker said about it
        std::string     m_Began;                    // the first line of an answer that held no parts file
        std::wstring    m_Cwd;                      // the folder the writer runs in: outside the project (see StartRound)
        std::string     m_Notes;                    // the checker's warnings and remarks about the last answer (it is accepted with them)
        bool            m_bAskedForWarnings = false;// a good file with warnings gets one more round, once, to correct them
        std::string     m_Status;                   // one line for the tab's bottom
        std::wstring    m_Candidate;                // preview: the good file, in m_Dir
        std::wstring    m_Good;                     // a good file with warnings, kept while one more round tries to correct them
        std::string     m_GoodNotes;
        HANDLE          m_hProcess = nullptr, m_hJob = nullptr;

        ~job() noexcept { Kill(); }

        static double Now() noexcept { return double( GetTickCount64() ) / 1000.0; }

        bool Start( const settings& S, const std::wstring& TempDir, std::string Page, std::string Sentence, std::string Current, std::string& Error ) noexcept
        {
            if( m_State == state::writing ) { Error = "a model is already being written"; return false; }
            if( const char* p = WhyNot( S ) ) { Error = p; return false; }
            if( Sentence.find_first_not_of( " \t\r\n" ) == std::string::npos ) { Error = "say in words what the model is"; return false; }
            Kill();
            m_Settings = S; m_Page = std::move( Page ); m_Sentence = std::move( Sentence ); m_Current = std::move( Current );
            m_Answer.clear(); m_Words.clear(); m_Notes.clear(); m_Good.clear(); m_GoodNotes.clear(); m_bAskedForWarnings = false; m_Candidate.clear(); m_Round = 0; m_Start = Now();
            std::error_code Ec;
            m_Dir = ( std::filesystem::path( TempDir ) / std::format( L"parts_writer_{}_{}", GetCurrentProcessId(), GetTickCount64() ) ).wstring();
            std::filesystem::create_directories( m_Dir, Ec );
            if( Ec ) { Error = "the temp folder could not be made"; return false; }
            if( !StartRound( Error ) ) { m_State = state::failed; m_Status = Error; return false; }
            return true;
        }

        // Call it every frame. True when the state changed (a round ended in a preview or a failure)
        bool Poll() noexcept
        {
            if( m_State != state::writing ) return false;
            if( WaitForSingleObject( m_hProcess, 0 ) == WAIT_TIMEOUT )
            {
                if( Now() - m_RoundStart <= double( m_Settings.m_TimeoutSeconds ) ) return false;
                Kill(); m_State = state::failed;
                m_Status = std::format( "the writer did not answer in {:.0f} s (round {}); nothing was saved", m_Settings.m_TimeoutSeconds, m_Round );
                return true;
            }
            DWORD Code = 1; GetExitCodeProcess( m_hProcess, &Code ); Kill();
            const std::string Raw = ReadAll( RoundFile( L"answer.txt" ) );
            if( Code != 0 && Raw.find_first_not_of( " \t\r\n" ) == std::string::npos )
            {
                std::string Log = ReadAll( RoundFile( L"log.txt" ) ); if( Log.size() > 300 ) Log.resize( 300 );
                m_State = state::failed; m_Status = std::format( "the writer ended with exit code {} and wrote nothing (round {}); nothing was saved. {}", Code, m_Round, Log );
                return true;
            }
            m_Answer = FileIn( Raw );
            m_Began.clear();
            if( m_Answer.empty() )
            {
                m_Words = "- the answer holds no parts file: it must be the file's text, beginning with the Parts record\n";
                // What it said instead, for the person: the first line that holds words (a writer that asks for a sign-in says so here)
                const auto a = Raw.find_first_not_of( " \t\r\n" );
                if( a != std::string::npos ) { m_Began = Raw.substr( a, Raw.find_first_of( "\r\n", a ) - a ); if( m_Began.size() > 160 ) m_Began.resize( 160 ); }
            }
            else
            {
                const auto File = RoundFile( L"model.xparts" );
                WriteAll( File, m_Answer );
                m_Words = Check( File );
                bool bWarnings = false; m_Notes = Notes( File, bWarnings );
                if( m_Words.empty() && bWarnings && !m_bAskedForWarnings && m_Round < m_Settings.m_Rounds )
                {
                    m_bAskedForWarnings = true; m_Good = File.wstring(); m_GoodNotes = m_Notes;      // one more round for the warnings; this file stays the fallback
                    std::string Error;
                    if( StartRound( Error ) ) return false;
                }
                if( m_Words.empty() )
                {
                    m_Candidate = File.wstring(); m_State = state::preview;
                    m_Status = std::format( "written in {} round{}, {:.0f} s; Accept puts it into the project", m_Round, m_Round == 1 ? "" : "s", Now() - m_Start );
                    if( !m_Notes.empty() ) m_Status += "\nThe checker also says:\n" + m_Notes;
                    return true;
                }
            }
            if( !m_Good.empty() )
            {
                m_Candidate = m_Good; m_Notes = m_GoodNotes; m_State = state::preview;
                m_Status = std::format( "written in {} rounds, {:.0f} s; Accept puts it into the project\nThe checker also says:\n{}", m_Round, Now() - m_Start, m_Notes );
                return true;
            }
            if( m_Round >= m_Settings.m_Rounds )
            {
                m_State = state::failed;
                m_Status = std::format( "after {} rounds the checker still says:\n{}Nothing was saved.", m_Round, m_Words );
                if( !m_Began.empty() ) m_Status += "\nThe writer's answer began: \"" + m_Began + "\"";
                return true;
            }
            std::string Error;
            if( !StartRound( Error ) ) { m_State = state::failed; m_Status = Error; return true; }
            return false;
        }

        // Stops the writer where it is. Nothing was saved, and nothing will be.
        bool Cancel() noexcept
        {
            if( m_State != state::writing ) return false;
            Kill(); m_State = state::cancelled; m_Status = "cancelled; nothing was saved"; m_Candidate.clear();
            return true;
        }

        // Drops a preview (or a failure's words)
        void Discard() noexcept
        {
            Kill(); m_Candidate.clear();
            if( m_State != state::idle ) { m_State = state::idle; m_Status = "discarded; nothing was saved"; }
        }

        std::string Info() const noexcept
        {
            switch( m_State )
            {
            case state::idle:       return m_Status.empty() ? "idle" : "idle (" + m_Status + ")";
            case state::writing:    return std::format( "writing... round {} of {}, {:.0f} s", m_Round, m_Settings.m_Rounds, Now() - m_Start );
            case state::preview:    return "preview: " + m_Status;
            case state::failed:     return "failed: " + m_Status;
            case state::cancelled:  return m_Status;
            }
            return {};
        }

        // What Accept changed, so that one Undo puts it back
        struct accepted
        {
            std::wstring m_File, m_WordsFile;
            bool         m_bHadFile = false, m_bHadWords = false;
            std::string  m_FileBefore, m_WordsBefore;
        };

        // What stands at Dest now, before an Accept: what one Undo puts back
        static accepted Before( const std::wstring& Dest ) noexcept
        {
            accepted A; std::error_code Ec;
            A.m_File = Dest; A.m_WordsFile = std::filesystem::path( Dest ).replace_extension( L".words.txt" ).wstring();
            A.m_bHadFile  = std::filesystem::exists( A.m_File, Ec );      if( A.m_bHadFile )  A.m_FileBefore  = ReadAll( A.m_File );
            A.m_bHadWords = std::filesystem::exists( A.m_WordsFile, Ec ); if( A.m_bHadWords ) A.m_WordsBefore = ReadAll( A.m_WordsFile );
            return A;
        }

        // Preview only: the good file goes to Dest, and the sentence is added to the small text file beside it (<name>.words.txt)
        bool Accept( const std::wstring& Dest, accepted& A, std::string& Error ) noexcept
        {
            if( m_State != state::preview || m_Candidate.empty() ) { Error = "there is no written model to accept"; return false; }
            const std::filesystem::path D( Dest ); std::error_code Ec;
            if( D.extension() != L".xparts" ) { Error = "the file to save into must end in .xparts"; return false; }
            std::filesystem::create_directories( D.parent_path(), Ec );
            A = Before( Dest );
            const std::string Text = ReadAll( m_Candidate );
            if( Text.empty() ) { Error = "the written model is no longer in the temp folder"; return false; }
            if( !WriteAll( A.m_File, Text ) ) { Error = "the file could not be written: " + D.string(); return false; }
            std::string Line = m_Sentence; for( auto& c : Line ) if( c == '\r' || c == '\n' ) c = ' ';
            WriteAll( A.m_WordsFile, A.m_WordsBefore + Line + "\n" );
            m_Candidate.clear(); m_State = state::idle; m_Status = "accepted: " + D.filename().string();
            return true;
        }

        static void Undo( const accepted& A ) noexcept
        {
            std::error_code Ec;
            if( A.m_bHadFile )  WriteAll( A.m_File, A.m_FileBefore );   else std::filesystem::remove( A.m_File, Ec );
            if( A.m_bHadWords ) WriteAll( A.m_WordsFile, A.m_WordsBefore ); else std::filesystem::remove( A.m_WordsFile, Ec );
        }

        // An undone Accept: the written model is a preview again, so that Redo can accept it once more
        void Reoffer( const std::string& Text ) noexcept
        {
            if( m_State == state::writing || m_Dir.empty() || Text.empty() ) return;
            const auto F = std::filesystem::path( m_Dir ) / L"undone.xparts";
            if( !WriteAll( F, Text ) ) return;
            m_Candidate = F.wstring(); m_State = state::preview; m_Status = "the accept was undone; the model is a preview again";
        }

        // What the writer reads in the round that starts now
        std::string Request() const noexcept
        {
            std::string R = "You write one 3D model as a text file, in the format described below. Answer with the file's text only: nothing before it, nothing after it, no code fence.\r\n\r\n"
                            "=== THE FORMAT ===\r\n" + m_Page + "\r\n\r\n=== WHAT IS WANTED ===\r\n" + m_Sentence + "\r\n";
            if( !m_Current.empty() ) R += "\r\n=== THE FILE AS IT STANDS (change it as wanted; keep everything the wish does not speak of) ===\r\n" + m_Current + "\r\n";
            if( m_Round > 1 )
            {
                R += "\r\n=== YOUR LAST ANSWER ===\r\n" + ( m_Answer.empty() ? std::string( "(no parts file)\r\n" ) : m_Answer );
                if( !m_Words.empty() ) R += "\r\n=== THE CHECKER SAID ABOUT IT (correct these and answer with the whole file again) ===\r\n" + m_Words;
                else                   R += "\r\n=== THE CHECKER ACCEPTS IT (answer with the whole file again, with each warning below corrected; if a warning is what is wanted, answer with the same file) ===\r\n";
                if( !m_Notes.empty() ) R += "\r\n=== THE CHECKER ALSO SAID (a warning is worth correcting, a remark needs nothing) ===\r\n" + m_Notes;
            }
            return R;
        }

    protected:

        std::filesystem::path RoundFile( const wchar_t* pName ) const noexcept { return std::filesystem::path( m_Dir ) / std::format( L"round{}_{}", m_Round, pName ); }

        static HANDLE Open( const std::filesystem::path& P, bool bRead ) noexcept
        {
            SECURITY_ATTRIBUTES SA{ sizeof( SA ), nullptr, TRUE };
            return CreateFileW( P.c_str(), bRead ? GENERIC_READ : GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &SA, bRead ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
        }

        bool StartRound( std::string& Error ) noexcept
        {
            ++m_Round; m_RoundStart = Now();
            if( !WriteAll( RoundFile( L"request.txt" ), Request() ) ) { Error = "the request could not be written to the temp folder"; return false; }
            HANDLE hIn = Open( RoundFile( L"request.txt" ), true ), hOut = Open( RoundFile( L"answer.txt" ), false ), hErr = Open( RoundFile( L"log.txt" ), false );
            auto Close = [&] { for( HANDLE h : { hIn, hOut, hErr } ) if( h && h != INVALID_HANDLE_VALUE ) CloseHandle( h ); };
            if( hIn == INVALID_HANDLE_VALUE || hOut == INVALID_HANDLE_VALUE || hErr == INVALID_HANDLE_VALUE ) { Close(); Error = "the round's files could not be opened in the temp folder"; return false; }
            STARTUPINFOW SI{}; SI.cb = sizeof( SI ); SI.dwFlags = STARTF_USESTDHANDLES; SI.hStdInput = hIn; SI.hStdOutput = hOut; SI.hStdError = hErr;
            PROCESS_INFORMATION PI{};
            std::wstring Cmd = WriterOf( m_Settings );
            // The writer runs in an empty folder of its own under the system's temp folder, not in the project: a writer such as the
            // claude command reads instruction files from the folder it starts in upwards, and nothing of the project but the request is to be sent.
            if( m_Cwd.empty() )
            {
                std::error_code Ec;
                const auto C = std::filesystem::temp_directory_path( Ec ) / std::format( L"xlion_parts_writer_{}", GetCurrentProcessId() );
                std::filesystem::create_directories( C, Ec );
                if( Ec || !std::filesystem::is_empty( C, Ec ) ) { Close(); Error = "the writer's own folder under the temp folder could not be made, or is not empty: " + C.string(); return false; }
                m_Cwd = C.wstring();
            }
            // The writer and whatever it starts die together with Cancel: a job object that kills its processes when it is closed
            m_hJob = CreateJobObjectW( nullptr, nullptr );
            if( m_hJob ) { JOBOBJECT_EXTENDED_LIMIT_INFORMATION L{}; L.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject( m_hJob, JobObjectExtendedLimitInformation, &L, sizeof( L ) ); }
            const BOOL Ok = CreateProcessW( nullptr, Cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, m_Cwd.c_str(), &SI, &PI );
            Close();
            if( !Ok )
            {
                if( m_hJob ) { CloseHandle( m_hJob ); m_hJob = nullptr; }
                Error = std::format( "the writer could not be started (Windows error {}): check the command in PartsWriterSettings", GetLastError() ); return false;
            }
            if( m_hJob ) AssignProcessToJobObject( m_hJob, PI.hProcess );
            ResumeThread( PI.hThread ); CloseHandle( PI.hThread );
            m_hProcess = PI.hProcess; m_State = state::writing;
            return true;
        }

        void Kill() noexcept
        {
            if( m_hProcess ) { TerminateProcess( m_hProcess, 1 ); WaitForSingleObject( m_hProcess, 2000 ); CloseHandle( m_hProcess ); m_hProcess = nullptr; }
            if( m_hJob ) { CloseHandle( m_hJob ); m_hJob = nullptr; }      // (kills what the writer started)
        }
    };
}
#endif
