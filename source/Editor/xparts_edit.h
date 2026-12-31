#ifndef XPARTS_EDIT_H
#define XPARTS_EDIT_H
#pragma once
//
// A parts file held as its own text, with every name and value known by its place in that text, and the named edits that the
// editor's views ask for: set a value, rewire, rename, copy a part, delete a part.
//
// The rule of this file (the edit contract, xLION_Docs areas/art/plans/mesh_common_language_2026-12-29.md):
//   * an edit rewrites only the lines it concerns; every other line stays as it is, byte for byte, comments and spacing too
//   * an edit made for an older revision of the text is refused, with nothing changed
//   * an edit that fails changes nothing
//   * nothing here knows about shapes: whether the model is still good is the checker's business, asked after the edit
//
// Standard library only, so that the text side can be tested without the engine.
//
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace xparts_edit
{
    struct cell   { std::size_t m_Begin = 0, m_End = 0; };                                  // [begin, end) inside its line
    struct row    { std::size_t m_Line = 0; std::vector<cell> m_Cells; };
    struct column { std::string m_Name; int m_First = 0; int m_Count = 1; };                // sss and fff take three cells
    struct record { std::string m_Name; std::size_t m_Header = 0; std::vector<column> m_Columns; std::vector<row> m_Rows; };

    // What an edit answers. m_Lines are the lines it changed, added or took away (numbered from 1, as an editor shows them,
    // in the text as it was before for a line taken away and as it is afterwards otherwise).
    struct result
    {
        bool                        m_bOk = false;
        bool                        m_bConflict = false;
        std::string                 m_Words;
        std::vector<std::size_t>    m_Lines;
        explicit operator bool() const noexcept { return m_bOk; }
    };

    enum class kind : std::uint8_t { PART, INPUT };          // a part and an input may carry the same name; the kind says which

    //--------------------------------------------------------------------------------------------------------------------
    // The text and where everything stands in it
    //--------------------------------------------------------------------------------------------------------------------
    struct doc
    {
        std::vector<std::string>    m_Lines;                // each with its own line end, so that Text() gives back the bytes
        std::vector<record>         m_Records;

        static bool isName( char c ) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

        static std::vector<cell> Cells( std::string_view L )
        {
            std::vector<cell> Out;
            std::size_t i = 0;
            while( i < L.size() )
            {
                if( L[i] == ' ' || L[i] == '\t' || L[i] == '\r' || L[i] == '\n' ) { ++i; continue; }
                std::size_t b = i;
                if( L[i] == '"' ) { ++i; while( i < L.size() && L[i] != '"' ) ++i; if( i < L.size() ) ++i; }
                else              { while( i < L.size() && L[i] != ' ' && L[i] != '\t' && L[i] != '\r' && L[i] != '\n' ) ++i; }
                Out.push_back( { b, i } );
            }
            return Out;
        }

        static std::string_view Trimmed( std::string_view L ) noexcept
        {
            while( !L.empty() && (L.front() == ' ' || L.front() == '\t') ) L.remove_prefix(1);
            while( !L.empty() && (L.back() == ' ' || L.back() == '\t' || L.back() == '\r' || L.back() == '\n') ) L.remove_suffix(1);
            return L;
        }

        static bool isRowLine( std::string_view L ) noexcept
        {
            L = Trimmed( L );
            return !L.empty() && !(L.size() >= 2 && L[0] == '/' && L[1] == '/');
        }

        // "[ Part : 6 ]" -> name and count
        static bool Header( std::string_view L, std::string& Name, std::size_t& Count )
        {
            L = Trimmed( L );
            if( L.size() < 5 || L.front() != '[' || L.back() != ']' ) return false;
            L = Trimmed( L.substr( 1, L.size() - 2 ) );
            const auto Colon = L.find( ':' );
            if( Colon == std::string_view::npos ) return false;
            const auto N = Trimmed( L.substr( 0, Colon ) ), C = Trimmed( L.substr( Colon + 1 ) );
            if( N.empty() || C.empty() ) return false;
            for( char c : N ) if( !isName(c) ) return false;
            Count = 0;
            for( char c : C ) { if( c < '0' || c > '9' ) return false; Count = Count * 10 + std::size_t(c - '0'); }
            Name = std::string( N );
            return true;
        }

        void Parse( std::string_view Text )
        {
            m_Lines.clear();
            for( std::size_t i = 0; i < Text.size(); )
            {
                auto e = Text.find( '\n', i );
                e = ( e == std::string_view::npos ) ? Text.size() : e + 1;
                m_Lines.emplace_back( Text.substr( i, e - i ) );
                i = e;
            }
            Index();
        }

        void Index()
        {
            m_Records.clear();
            for( std::size_t i = 0; i < m_Lines.size(); ++i )
            {
                record R; std::size_t Count = 0;
                if( !Header( m_Lines[i], R.m_Name, Count ) ) continue;
                R.m_Header = i;
                std::size_t k = i + 1;
                while( k < m_Lines.size() && !isRowLine( m_Lines[k] ) ) ++k;                 // the line of the columns
                if( k >= m_Lines.size() ) break;
                {
                    const std::string& L = m_Lines[k]; int First = 0;
                    for( std::size_t c = 0; c < L.size(); ++c )
                    {
                        if( L[c] != ':' || c == 0 || !isName( L[c-1] ) ) continue;
                        std::size_t b = c; while( b > 0 && isName( L[b-1] ) ) --b;
                        std::size_t e = c + 1; while( e < L.size() && isName( L[e] ) ) ++e;
                        column C; C.m_Name = L.substr( b, c - b ); C.m_First = First; C.m_Count = int( e - c - 1 ); if( C.m_Count < 1 ) C.m_Count = 1;
                        First += C.m_Count; R.m_Columns.push_back( C ); c = e;
                    }
                }
                for( ++k; k < m_Lines.size() && R.m_Rows.size() < Count; ++k )
                {
                    if( !isRowLine( m_Lines[k] ) ) continue;
                    std::string N; std::size_t C2;
                    if( Header( m_Lines[k], N, C2 ) ) break;                                 // fewer rows than the header says
                    R.m_Rows.push_back( { k, Cells( m_Lines[k] ) } );
                }
                i = k - 1;
                m_Records.push_back( std::move(R) );
            }
        }

        std::string Text() const { std::string S; for( auto& L : m_Lines ) S += L; return S; }

        // The revision of the text: a short name for exactly these bytes (FNV-1a, 64 bit).
        std::string Revision() const
        {
            std::uint64_t H = 1469598103934665603ull;
            for( auto& L : m_Lines ) for( unsigned char c : L ) { H ^= c; H *= 1099511628211ull; }
            char B[20]; std::snprintf( B, sizeof(B), "%016llx", static_cast<unsigned long long>(H) );
            return B;
        }

        const record* Record( std::string_view Name ) const noexcept { for( auto& R : m_Records ) if( R.m_Name == Name ) return &R; return nullptr; }

        static const column* Column( const record& R, std::string_view Name ) noexcept { for( auto& C : R.m_Columns ) if( C.m_Name == Name ) return &C; return nullptr; }

        std::string_view Raw( const row& R, int iCell ) const noexcept
        {
            if( iCell < 0 || iCell >= int(R.m_Cells.size()) ) return {};
            return std::string_view( m_Lines[R.m_Line] ).substr( R.m_Cells[iCell].m_Begin, R.m_Cells[iCell].m_End - R.m_Cells[iCell].m_Begin );
        }

        static std::string_view Unquoted( std::string_view V ) noexcept
        {
            if( V.size() >= 2 && V.front() == '"' && V.back() == '"' ) return V.substr( 1, V.size() - 2 );
            return V;
        }

        std::string_view Value( const row& R, int iCell ) const noexcept { return Unquoted( Raw( R, iCell ) ); }

        const row* Row( const record& R, std::string_view FirstCell ) const noexcept
        {
            for( auto& W : R.m_Rows ) if( Value( W, 0 ) == FirstCell ) return &W;
            return nullptr;
        }

        // Puts new text in the place of one cell and finds the cells of that line again.
        void Put( std::size_t Line, cell C, std::string_view NewText )
        {
            m_Lines[Line].replace( C.m_Begin, C.m_End - C.m_Begin, NewText );
        }
    };

    //--------------------------------------------------------------------------------------------------------------------
    // Small helpers of the edits
    //--------------------------------------------------------------------------------------------------------------------
    namespace details
    {
        inline bool isIdentifier( std::string_view N ) noexcept
        {
            if( N.empty() || (N[0] >= '0' && N[0] <= '9') ) return false;
            for( char c : N ) if( !doc::isName(c) ) return false;
            return true;
        }

        // The names used in a formula, in the order they stand (a name is letters, digits and _ and does not start with a digit).
        inline std::vector<std::pair<std::size_t, std::size_t>> Words( std::string_view F )
        {
            std::vector<std::pair<std::size_t, std::size_t>> Out;
            for( std::size_t i = 0; i < F.size(); )
            {
                if( !doc::isName( F[i] ) ) { ++i; continue; }
                std::size_t b = i; while( i < F.size() && doc::isName( F[i] ) ) ++i;
                if( !(F[b] >= '0' && F[b] <= '9') ) Out.push_back( { b, i } );
            }
            return Out;
        }

        inline std::string ReplaceWord( std::string_view F, std::string_view Old, std::string_view New, bool& bChanged )
        {
            std::string Out; std::size_t Last = 0;
            for( auto [b, e] : Words( F ) )
            {
                if( F.substr( b, e - b ) != Old ) continue;
                Out.append( F.substr( Last, b - Last ) ); Out.append( New ); Last = e; bChanged = true;
            }
            Out.append( F.substr( Last ) );
            return Out;
        }

        inline result Fail( std::string Words ) { result R; R.m_Words = std::move(Words); return R; }

        inline void SetCount( doc& D, std::size_t HeaderLine, std::size_t NewCount )
        {
            std::string& L = D.m_Lines[HeaderLine];
            const auto Colon = L.find( ':' );
            std::size_t b = Colon + 1; while( b < L.size() && (L[b] == ' ' || L[b] == '\t') ) ++b;
            std::size_t e = b; while( e < L.size() && L[e] >= '0' && L[e] <= '9' ) ++e;
            L.replace( b, e - b, std::to_string( NewCount ) );
        }

        // Which columns of which records hold formulas, and which hold the name of a part.
        struct where { const char* m_pRecord; const char* m_pColumn; };
        inline constexpr where s_Formulas[]  = { {"Value","Formula"}, {"Part","Size"}, {"Part","Pos"}, {"Part","Rot"}, {"Arg","Value"}
                                                , {"Repeat","Count"}, {"Repeat","Step"}, {"Repeat","Turn"}
                                                , {"Hinge","At"}, {"Hinge","Angle"}, {"Hinge","Min"}, {"Hinge","Max"}
                                                , {"Group","Pos"}, {"Group","Count"}, {"Group","Step"}, {"Group","Turn"}
                                                , {"Profile","R"}, {"Profile","Y"}, {"Path","Point"}
                                                , {"Light","At"}, {"Light","Color"}, {"Light","Intensity"}, {"Light","Radius"} };
        inline constexpr where s_PartNames[] = { {"Part","Name"}, {"Part","On"}, {"Arg","Part"}, {"Repeat","Part"}, {"Light","On"} };
        inline constexpr where s_PartLists[] = { {"Hinge","Parts"}, {"Group","Parts"} };             // several names in one cell, spaces between
        // One more list of parts stands in the Arg record: the Value of a line whose Name is "cuts" (the parts a cutter is taken
        // out of). Every other Arg's Value is a formula. The two are told apart by the line, not by the column.
        inline bool isCuts( const doc& D, const row& W ) noexcept
        {
            const record* pA = D.Record( "Arg" ); const column* pN = pA ? doc::Column( *pA, "Name" ) : nullptr;
            return pN && D.Value( W, pN->m_First ) == "cuts";
        }

        // A third kind of Arg line: Name "file", the parts file a part of shape "use" is made from. Its Value is a file name.
        inline bool isFile( const doc& D, const row& W ) noexcept
        {
            const record* pA = D.Record( "Arg" ); const column* pN = pA ? doc::Column( *pA, "Name" ) : nullptr;
            return pN && D.Value( W, pN->m_First ) == "file";
        }
        // The words of a list of parts (spaces or commas between), and the part of this file each one names:
        // "all:leg" and "same:leg" name leg, "rail.1" names rail, "drawer1/front" (a part inside a used file) names drawer1.
        struct part_word { std::size_t m_Begin, m_End, m_HeadBegin, m_HeadEnd; };
        inline std::vector<part_word> PartWords( std::string_view V )
        {
            std::vector<part_word> L;
            for( std::size_t i = 0; i < V.size(); )
            {
                if( V[i] == ' ' || V[i] == ',' || V[i] == '\t' ) { ++i; continue; }
                std::size_t e = i; while( e < V.size() && V[e] != ' ' && V[e] != ',' && V[e] != '\t' ) ++e;
                std::size_t b = i; if( const auto c = V.substr( i, e - i ).find( ':' ); c != std::string_view::npos ) b = i + c + 1;
                std::size_t h = b; while( h < e && V[h] != '/' && V[h] != '.' ) ++h;
                L.push_back( { i, e, b, h } ); i = e;
            }
            return L;
        }
        // Old -> New wherever a word of the list names the part Old (also as all:Old, Old.1, Old/inner)
        inline std::string ReplacePart( std::string_view V, std::string_view Old, std::string_view New, bool& bChanged )
        {
            std::string Out; std::size_t Last = 0;
            for( auto& W : PartWords( V ) )
            {
                if( V.substr( W.m_HeadBegin, W.m_HeadEnd - W.m_HeadBegin ) != Old ) continue;
                Out.append( V.substr( Last, W.m_HeadBegin - Last ) ); Out.append( New ); Last = W.m_HeadEnd; bChanged = true;
            }
            Out.append( V.substr( Last ) );
            return Out;
        }
        // -> the first word of the list that names a part inside the used file Name ("Name/inner"), or nothing
        inline std::string_view InsideOf( std::string_view V, std::string_view Name )
        {
            for( auto& W : PartWords( V ) )
                if( V.substr( W.m_HeadBegin, W.m_HeadEnd - W.m_HeadBegin ) == Name && W.m_HeadEnd < W.m_End && V[W.m_HeadEnd] == '/' ) return V.substr( W.m_HeadBegin, W.m_End - W.m_HeadBegin );
            return {};
        }

        // The part named in a cell: "all:leg" names leg.
        inline std::string_view PartIn( std::string_view V ) noexcept { return V.substr( 0, 4 ) == "all:" ? V.substr( 4 ) : V; }
    }

    // Every edit starts here: the revision the edit was made for must still be the text's revision. An empty one skips the test
    // (an edit made this instant by the view that has just read the text).
    inline bool Stale( const doc& D, std::string_view MadeFor, result& R )
    {
        if( MadeFor.empty() || D.Revision() == MadeFor ) return false;
        R = {}; R.m_bConflict = true;
        R.m_Words = "the file changed since this edit was made (it is at revision " + D.Revision() + ", the edit was made for " + std::string(MadeFor) + "); nothing was changed";
        return true;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // SET: one cell of one row. A rewire of a part's input is this, with a formula as the new text.
    //   Record "Part", row "shelf", column "Size", index 2, text "depth - 0.2"
    // Text that stood in quotes stays in quotes; a plain number stays plain.
    //--------------------------------------------------------------------------------------------------------------------
    inline result Set( doc& D, std::string_view Record, std::string_view RowName, std::string_view Column, int Index, std::string_view NewText, std::string_view MadeFor = {} )
    {
        result R; if( Stale( D, MadeFor, R ) ) return R;
        const record* pR = D.Record( Record );                  if( !pR ) return details::Fail( "the file has no " + std::string(Record) + " record" );
        const row*    pW = D.Row( *pR, RowName );               if( !pW ) return details::Fail( "there is no " + std::string(Record) + " called " + std::string(RowName) );
        const column* pC = doc::Column( *pR, Column );          if( !pC ) return details::Fail( std::string(Record) + " has no column " + std::string(Column) );
        if( Index < 0 || Index >= pC->m_Count )                           return details::Fail( std::string(Column) + " has " + std::to_string(pC->m_Count) + " values" );
        const int iCell = pC->m_First + Index;
        if( iCell >= int(pW->m_Cells.size()) )                            return details::Fail( "the line of " + std::string(RowName) + " is shorter than its columns" );
        if( NewText.find( '"' ) != std::string_view::npos || NewText.find( '\n' ) != std::string_view::npos ) return details::Fail( "a value cannot hold a quote or a line end" );
        const bool bQuoted = D.Raw( *pW, iCell ).substr( 0, 1 ) == "\"";
        if( !bQuoted && NewText.find_first_of( " \t" ) != std::string_view::npos ) return details::Fail( "this value is a plain number and cannot hold a space" );
        if( D.Value( *pW, iCell ) == NewText ) { R.m_bOk = true; R.m_Words = "it already is " + std::string(NewText); return R; }
        const std::size_t Line = pW->m_Line;
        D.Put( Line, pW->m_Cells[iCell], bQuoted ? "\"" + std::string(NewText) + "\"" : std::string(NewText) );
        D.Index();
        R.m_bOk = true; R.m_Lines = { Line + 1 };
        R.m_Words = std::string(RowName) + "." + std::string(Column) + ( pC->m_Count > 1 ? "[" + std::to_string(Index) + "]" : std::string() ) + " = " + std::string(NewText);
        return R;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // RENAME: the declaration and every place that refers to it, and nothing that only looks like it. A part is named in
    // Part.Name, Part.On, Arg.Part and so on; an input (a Param or a Value) in its own Name and inside formulas.
    //--------------------------------------------------------------------------------------------------------------------
    inline result Rename( doc& D, kind Kind, std::string_view Old, std::string_view New, std::string_view MadeFor = {} )
    {
        result R; if( Stale( D, MadeFor, R ) ) return R;
        if( !details::isIdentifier( New ) ) return details::Fail( "'" + std::string(New) + "' is not a name (letters, digits and _, not starting with a digit)" );
        if( Old == New ) { R.m_bOk = true; R.m_Words = "it is already called " + std::string(New); return R; }

        auto Declared = [&]( std::initializer_list<const char*> Records, std::string_view Name )
        {
            for( auto* N : Records ) if( auto* pR = D.Record( N ) ; pR && D.Row( *pR, Name ) ) return true;
            return false;
        };
        const bool bPart = Kind == kind::PART;
        if( bPart ? !Declared( {"Part"}, Old ) : !Declared( {"Param","Value"}, Old ) ) return details::Fail( std::string( bPart ? "there is no part called " : "there is no input called " ) + std::string(Old) );
        if( bPart ?  Declared( {"Part"}, New ) :  Declared( {"Param","Value"}, New ) ) return details::Fail( std::string( bPart ? "a part called " : "an input called " ) + std::string(New) + " is there already" );

        doc Work = D; std::set<std::size_t> Changed;
        const row* pNow = nullptr;          // the row of the cell an edit is looking at
        auto Each = [&]( std::string_view Record, std::string_view Column, auto&& Fn )
        {
            // Cells are replaced from the last to the first of a line, so that the places of the earlier ones stay true.
            const record* pR = Work.Record( Record ); if( !pR ) return;
            const column* pC = doc::Column( *pR, Column ); if( !pC ) return;
            for( auto& W : pR->m_Rows )
                for( int i = pC->m_First + pC->m_Count - 1; i >= pC->m_First; --i )
                {
                    if( i >= int(W.m_Cells.size()) ) continue;
                    const std::string_view Raw = Work.Raw( W, i ); const bool bQuoted = Raw.substr( 0, 1 ) == "\"";
                    std::string NewValue; pNow = &W;
                    if( !Fn( doc::Unquoted( Raw ), NewValue ) ) continue;
                    const std::size_t Line = W.m_Line; const cell C = W.m_Cells[i];
                    Work.m_Lines[Line].replace( C.m_Begin, C.m_End - C.m_Begin, bQuoted ? "\"" + NewValue + "\"" : NewValue );
                    Changed.insert( Line );
                }
        };

        if( bPart )
        {
            for( auto& W : details::s_PartNames )
            {
                Each( W.m_pRecord, W.m_pColumn, [&]( std::string_view V, std::string& Out )
                {
                    if( std::string_view( W.m_pColumn ) == "On" ) { bool b = false; Out = details::ReplacePart( V, Old, New, b ); return b; }     // several words, and parts inside a used file
                    if( details::PartIn( V ) != Old ) return false;
                    Out = std::string( V.substr( 0, V.size() - Old.size() ) ) + std::string( New ); return true;
                });
                Work.Index();
            }
            for( auto& W : details::s_PartLists )
            {
                Each( W.m_pRecord, W.m_pColumn, [&]( std::string_view V, std::string& Out )
                {
                    bool b = false; Out = details::ReplacePart( V, Old, New, b ); return b;
                });
                Work.Index();
            }
            Each( "Arg", "Value", [&]( std::string_view V, std::string& Out )       // the parts a cutter is taken out of
            {
                if( !details::isCuts( Work, *pNow ) ) return false;
                bool b = false; Out = details::ReplacePart( V, Old, New, b ); return b;
            });
            Work.Index();
        }
        else
        {
            for( auto* N : { "Param", "Value" } )
            {
                Each( N, "Name", [&]( std::string_view V, std::string& Out ) { if( V != Old ) return false; Out = std::string(New); return true; } );
                Work.Index();
            }
            for( auto& W : details::s_Formulas )
            {
                Each( W.m_pRecord, W.m_pColumn, [&]( std::string_view V, std::string& Out )
                {
                    if( std::string_view( W.m_pRecord ) == "Arg" && ( details::isCuts( Work, *pNow ) || details::isFile( Work, *pNow ) ) ) return false;     // names of parts or of a file, not a formula
                    bool b = false; Out = details::ReplaceWord( V, Old, New, b ); return b;
                });
                Work.Index();
            }
        }

        D = std::move( Work );
        R.m_bOk = true; for( auto L : Changed ) R.m_Lines.push_back( L + 1 );
        R.m_Words = std::string( bPart ? "part " : "input " ) + std::string(Old) + " is now called " + std::string(New) + " (" + std::to_string( Changed.size() ) + " lines)";
        return R;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // COPY A PART: a new line after the last part, the same as the line of Like but for the name, and a copy of each of its
    // Arg lines after the last Arg line. Where the copy stands is
    // then a Set of its Pos; until then the checker will say that it is hidden inside the one it was copied from.
    //--------------------------------------------------------------------------------------------------------------------
    inline result CopyPart( doc& D, std::string_view Like, std::string_view NewName, std::string_view MadeFor = {} )
    {
        result R; if( Stale( D, MadeFor, R ) ) return R;
        if( !details::isIdentifier( NewName ) ) return details::Fail( "'" + std::string(NewName) + "' is not a name (letters, digits and _, not starting with a digit)" );
        const record* pR = D.Record( "Part" );     if( !pR ) return details::Fail( "the file has no Part record" );
        const row*    pW = D.Row( *pR, Like );     if( !pW ) return details::Fail( "there is no part called " + std::string(Like) );
        if( D.Row( *pR, NewName ) )                           return details::Fail( "a part called " + std::string(NewName) + " is there already" );
        std::string Line = D.m_Lines[pW->m_Line];
        Line.replace( pW->m_Cells[0].m_Begin, pW->m_Cells[0].m_End - pW->m_Cells[0].m_Begin, "\"" + std::string(NewName) + "\"" );
        if( Line.empty() || Line.back() != '\n' ) Line += '\n';
        const std::size_t After = pR->m_Rows.back().m_Line, Header = pR->m_Header, Count = pR->m_Rows.size();
        if( D.m_Lines[After].empty() || D.m_Lines[After].back() != '\n' ) D.m_Lines[After] += '\n';
        D.m_Lines.insert( D.m_Lines.begin() + After + 1, Line );
        details::SetCount( D, Header, Count + 1 );
        D.Index();
        R.m_bOk = true; R.m_Lines = { Header + 1, After + 2 };
        // Its Arg lines come with it: without them a copy is another thing (a tube without its path, a used file without its
        // file, a part that takes away turned into a solid one)
        std::size_t nArgs = 0;
        if( const record* pA = D.Record( "Arg" ) ) if( const column* pP = doc::Column( *pA, "Part" ) )
        {
            std::vector<std::string> New;
            for( auto& W : pA->m_Rows ) if( D.Value( W, pP->m_First ) == Like )
            {
                std::string L = D.m_Lines[W.m_Line]; const cell C = W.m_Cells[pP->m_First];
                L.replace( C.m_Begin, C.m_End - C.m_Begin, "\"" + std::string(NewName) + "\"" );
                if( L.empty() || L.back() != '\n' ) L += '\n';
                New.push_back( std::move( L ) );
            }
            if( !New.empty() )
            {
                const std::size_t Last = pA->m_Rows.back().m_Line, ArgHeader = pA->m_Header, ArgCount = pA->m_Rows.size();
                if( D.m_Lines[Last].empty() || D.m_Lines[Last].back() != '\n' ) D.m_Lines[Last] += '\n';
                D.m_Lines.insert( D.m_Lines.begin() + Last + 1, New.begin(), New.end() );
                details::SetCount( D, ArgHeader, ArgCount + New.size() );
                R.m_Lines.push_back( ArgHeader + 1 ); for( std::size_t i = 0; i < New.size(); ++i ) R.m_Lines.push_back( Last + 2 + i );
                nArgs = New.size();
                D.Index();
            }
        }
        R.m_Words = "a new part " + std::string(NewName) + ", a copy of " + std::string(Like) + ( nArgs ? " with its " + std::to_string( nArgs ) + ( nArgs == 1 ? " Arg line" : " Arg lines" ) : std::string() );
        return R;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // NEW INPUT: one more line in Param, after the last one: a slider that nothing uses yet. A formula takes it up with a Set
    // afterwards; until then the checker warns that nothing uses it. (2026-12-30: an AI that made a bench from the manual
    // alone had to replace the whole text to add one slider.)
    //   name "slats", value 3, from 2 to 4, in steps of 1, "how many boards the backrest has"
    //--------------------------------------------------------------------------------------------------------------------
    inline result NewInput( doc& D, std::string_view Name, std::string_view Value, std::string_view Min, std::string_view Max, std::string_view Step, std::string_view Help, std::string_view MadeFor = {} )
    {
        result R; if( Stale( D, MadeFor, R ) ) return R;
        if( !details::isIdentifier( Name ) ) return details::Fail( "'" + std::string(Name) + "' is not a name (letters, digits and _, not starting with a digit)" );
        for( auto p : { "min", "max", "over", "abs", "floor", "round", "sin", "cos", "tan", "sqrt", "atan2", "i", "k" } )
            if( Name == p ) return details::Fail( "'" + std::string(Name) + "' is a word of the formulas and cannot be a name" );
        const record* pR = D.Record( "Param" );
        if( !pR || pR->m_Rows.empty() ) return details::Fail( "the file has no input yet: the first one is written with the whole text (a Param record with its columns)" );
        if( D.Row( *pR, Name ) ) return details::Fail( "an input called " + std::string(Name) + " is there already" );
        if( const record* pV = D.Record( "Value" ) ) if( D.Row( *pV, Name ) ) return details::Fail( "a value called " + std::string(Name) + " is there already" );
        auto Number = []( std::string_view T, float& Out ) { const std::string S( T ); char* pEnd = nullptr; Out = std::strtof( S.c_str(), &pEnd ); return !S.empty() && pEnd == S.c_str() + S.size(); };
        float v = 0, lo = 0, hi = 0, st = 0;
        if( !Number( Value, v ) )  return details::Fail( "the value \"" + std::string(Value) + "\" is not a number" );
        if( !Number( Min, lo ) )   return details::Fail( "the lowest value \"" + std::string(Min) + "\" is not a number" );
        if( !Number( Max, hi ) )   return details::Fail( "the highest value \"" + std::string(Max) + "\" is not a number" );
        if( Step.empty() ) Step = "0";
        if( !Number( Step, st ) || st < 0 ) return details::Fail( "the step \"" + std::string(Step) + "\" is not a number from 0 up (0: any value)" );
        if( !( lo < hi ) )         return details::Fail( "the lowest value " + std::string(Min) + " must be below the highest " + std::string(Max) );
        if( v < lo || v > hi )     return details::Fail( "the value " + std::string(Value) + " is outside " + std::string(Min) + " to " + std::string(Max) );
        if( Help.find( '"' ) != std::string_view::npos || Help.find( '\n' ) != std::string_view::npos ) return details::Fail( "the help text cannot hold a quote or a line break" );
        std::string Line = " ";
        for( auto& C : pR->m_Columns )
        {
            Line += ' ';
            if(      C.m_Name == "Name" )  Line += "\"" + std::string(Name) + "\"";
            else if( C.m_Name == "Value" ) Line += std::string(Value);
            else if( C.m_Name == "Min" )   Line += std::string(Min);
            else if( C.m_Name == "Max" )   Line += std::string(Max);
            else if( C.m_Name == "Step" )  Line += std::string(Step);
            else if( C.m_Name == "Help" )  Line += "\"" + std::string(Help) + "\"";
            else return details::Fail( "the Param record has a column '" + C.m_Name + "' this edit does not know" );
            Line += ' ';
        }
        if( st > 0 && !doc::Column( *pR, "Step" ) ) return details::Fail( "this file's inputs have no Step column (it is version 1): a step needs version 2 or later" );
        while( !Line.empty() && Line.back() == ' ' ) Line.pop_back();
        Line += '\n';
        const std::size_t After = pR->m_Rows.back().m_Line, Header = pR->m_Header, Count = pR->m_Rows.size();
        if( D.m_Lines[After].empty() || D.m_Lines[After].back() != '\n' ) D.m_Lines[After] += '\n';
        D.m_Lines.insert( D.m_Lines.begin() + After + 1, Line );
        details::SetCount( D, Header, Count + 1 );
        D.Index();
        R.m_bOk = true; R.m_Lines = { Header + 1, After + 2 };
        R.m_Words = "a new input " + std::string(Name) + " = " + std::string(Value) + " (" + std::string(Min) + " to " + std::string(Max) + "); nothing uses it yet";
        return R;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // DELETE A PART: its line, the lines of Arg and Repeat that are about it, and its name in the lists of a Hinge or Group
// and in the list of a part that is cut out of it (Arg cuts; refused while it is the only part on that list).
    // Refused while another part stands on it (that part would hang in the air), and while it is the only part of a hinge or
    // a group (which would then turn or repeat nothing): what was meant there is the person's choice.
    //--------------------------------------------------------------------------------------------------------------------
    inline result DeletePart( doc& D, std::string_view Name, std::string_view MadeFor = {} )
    {
        result R; if( Stale( D, MadeFor, R ) ) return R;
        const record* pR = D.Record( "Part" );     if( !pR ) return details::Fail( "the file has no Part record" );
        const row*    pW = D.Row( *pR, Name );     if( !pW ) return details::Fail( "there is no part called " + std::string(Name) );
        if( const column* pOn = doc::Column( *pR, "On" ) )
            for( auto& W : pR->m_Rows )
            {
                if( &W == pW ) continue;
                const std::string_view On = D.Value( W, pOn->m_First );
                for( auto& Wd : details::PartWords( On ) ) if( On.substr( Wd.m_HeadBegin, Wd.m_HeadEnd - Wd.m_HeadBegin ) == Name )
                    return details::Fail( "part " + std::string( D.Value( W, 0 ) ) + " stands on " + std::string( On.substr( Wd.m_HeadBegin, Wd.m_End - Wd.m_HeadBegin ) ) + "; give it something else to stand on first" );
            }
        // A lamp that sits on it would be left naming a part that is not there, and the checks would refuse the whole model
        if( const record* pL = D.Record( "Light" ) ) if( const column* pOn = doc::Column( *pL, "On" ) )
            for( auto& W : pL->m_Rows ) if( D.Value( W, pOn->m_First ) == Name )
                return details::Fail( "the light " + std::string( D.Value( W, 0 ) ) + " sits on " + std::string(Name) + "; take the light away first (-Do delete -Kind light), or set its On to another part" );
        // A part inside it (it is a used file) that a hinge, a group or a part that takes away names: that is the person's choice too
        for( auto& L : details::s_PartLists )
            if( const record* pO = D.Record( L.m_pRecord ) ) if( const column* pC = doc::Column( *pO, L.m_pColumn ) )
                for( auto& W : pO->m_Rows ) if( const auto In = details::InsideOf( D.Value( W, pC->m_First ), Name ); !In.empty() )
                    return details::Fail( std::string( L.m_pRecord ) + " " + std::string( D.Value( W, 0 ) ) + " names " + std::string( In ) + ", a part inside " + std::string(Name) + "; change that first" );
        if( const record* pA = D.Record( "Arg" ) ) if( const column* pV = doc::Column( *pA, "Value" ) )
            for( auto& W : pA->m_Rows ) if( details::isCuts( D, W ) && D.Value( W, 0 ) != Name ) if( const auto In = details::InsideOf( D.Value( W, pV->m_First ), Name ); !In.empty() )
                return details::Fail( "part " + std::string( D.Value( W, 0 ) ) + " is cut out of " + std::string( In ) + ", a part inside " + std::string(Name) + "; change that first" );

        struct gone { std::size_t m_Header; std::size_t m_Left; };
        struct less { std::size_t m_Line; cell m_Cell; std::string m_New; };
        std::vector<std::size_t> Lines; std::vector<gone> Counts; std::vector<less> Lists;
        for( auto& L : details::s_PartLists )
        {
            const record* pO = D.Record( L.m_pRecord ); if( !pO ) continue;
            const column* pC = doc::Column( *pO, L.m_pColumn ); if( !pC ) continue;
            for( auto& W : pO->m_Rows )
            {
                const std::string_view V = D.Value( W, pC->m_First ); std::string Kept; bool bFound = false;
                for( auto [b, e] : details::Words( V ) )
                {
                    if( V.substr( b, e - b ) == Name ) { bFound = true; continue; }
                    if( !Kept.empty() ) Kept += ' ';
                    Kept.append( V.substr( b, e - b ) );
                }
                if( !bFound ) continue;
                if( Kept.empty() ) return details::Fail( std::string(Name) + " is the only part of " + L.m_pRecord + " " + std::string( D.Value( W, 0 ) ) + "; take that away first" );
                Lists.push_back( { W.m_Line, W.m_Cells[pC->m_First], "\"" + Kept + "\"" } );
            }
        }
        if( const record* pA = D.Record( "Arg" ) ) if( const column* pV = doc::Column( *pA, "Value" ) )
            for( auto& W : pA->m_Rows )
            {
                if( !details::isCuts( D, W ) || D.Value( W, 0 ) == Name ) continue;      // (a cutter's own lines go with it, below)
                const std::string_view V = D.Value( W, pV->m_First ); std::string Kept; bool bFound = false;
                for( auto [b, e] : details::Words( V ) )
                {
                    if( V.substr( b, e - b ) == Name ) { bFound = true; continue; }
                    if( !Kept.empty() ) Kept += ' ';
                    Kept.append( V.substr( b, e - b ) );
                }
                if( !bFound ) continue;
                if( Kept.empty() ) return details::Fail( std::string(Name) + " is the only part that " + std::string( D.Value( W, 0 ) ) + " is cut out of; take " + std::string( D.Value( W, 0 ) ) + " away first" );
                Lists.push_back( { W.m_Line, W.m_Cells[pV->m_First], "\"" + Kept + "\"" } );
            }
        for( auto& L : Lists ) D.Put( L.m_Line, L.m_Cell, L.m_New );
        Lines.push_back( pW->m_Line ); Counts.push_back( { pR->m_Header, pR->m_Rows.size() - 1 } );
        for( auto* N : { "Arg", "Repeat" } )
        {
            const record* pO = D.Record( N ); if( !pO ) continue;
            const column* pC = doc::Column( *pO, "Part" ); if( !pC ) continue;
            std::size_t n = 0;
            for( auto& W : pO->m_Rows ) if( D.Value( W, pC->m_First ) == Name ) { Lines.push_back( W.m_Line ); ++n; }
            if( n ) Counts.push_back( { pO->m_Header, pO->m_Rows.size() - n } );
        }
        for( auto& C : Counts ) details::SetCount( D, C.m_Header, C.m_Left );
        std::set<std::size_t> Sorted( Lines.begin(), Lines.end() );
        for( auto it = Sorted.rbegin(); it != Sorted.rend(); ++it ) D.m_Lines.erase( D.m_Lines.begin() + *it );
        D.Index();
        R.m_bOk = true; for( auto& L : Lists ) Sorted.insert( L.m_Line );
        for( auto L : Sorted ) R.m_Lines.push_back( L + 1 );
        R.m_Words = "part " + std::string(Name) + " is gone (" + std::to_string( Sorted.size() ) + " lines)";
        return R;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // NEW LIGHT: one more line in Light, or the record itself when the model had no lamp (it stands after Hinge and before
    // Group, where the format looks for it). The lamp is white-warm, strength 4, reach 5 m: a lantern. Set changes each value.
    //   name "lamp", on the part "glass" (or "-" for none), at 0 1.2 0
    //--------------------------------------------------------------------------------------------------------------------
    inline result NewLight( doc& D, std::string_view Name, std::string_view On, std::string_view X, std::string_view Y, std::string_view Z, std::string_view MadeFor = {} )
    {
        result R; if( Stale( D, MadeFor, R ) ) return R;
        if( !details::isIdentifier( Name ) ) return details::Fail( "'" + std::string(Name) + "' is not a name (letters, digits and _, not starting with a digit)" );
        if( On.empty() ) On = "-";
        if( On != "-" ) { const record* pP = D.Record( "Part" ); if( !pP || !D.Row( *pP, On ) ) return details::Fail( "there is no part called " + std::string(On) + " for the light to sit on (\"-\" for none)" ); }
        for( auto V : { X, Y, Z } ) if( V.empty() || V.find( '"' ) != std::string_view::npos || V.find( '\n' ) != std::string_view::npos ) return details::Fail( "the place needs three values (numbers or formulas), without quotes" );
        const record* pR = D.Record( "Light" );
        if( pR && D.Row( *pR, Name ) ) return details::Fail( "a light called " + std::string(Name) + " is there already" );
        if( pR && pR->m_Rows.size() >= 8 ) return details::Fail( "the model has 8 lights already; a model carries 8 at most" );
        auto Q = []( std::string_view V ) { return "\"" + std::string(V) + "\""; };
        if( pR && !pR->m_Rows.empty() )
        {
            std::string Line = " ";
            for( auto& C : pR->m_Columns )
            {
                Line += ' ';
                if(      C.m_Name == "Name" )      Line += Q( Name );
                else if( C.m_Name == "On" )        Line += Q( On );
                else if( C.m_Name == "At" )        Line += Q( X ) + " " + Q( Y ) + " " + Q( Z );
                else if( C.m_Name == "Color" )     Line += "\"1\" \"0.85\" \"0.6\"";
                else if( C.m_Name == "Intensity" ) Line += "\"4\"";
                else if( C.m_Name == "Radius" )    Line += "\"5\"";
                else return details::Fail( "the Light record has a column '" + C.m_Name + "' this edit does not know" );
                Line += ' ';
            }
            while( !Line.empty() && Line.back() == ' ' ) Line.pop_back();
            Line += '\n';
            const std::size_t After = pR->m_Rows.back().m_Line, Header = pR->m_Header, Count = pR->m_Rows.size();
            if( D.m_Lines[After].empty() || D.m_Lines[After].back() != '\n' ) D.m_Lines[After] += '\n';
            D.m_Lines.insert( D.m_Lines.begin() + After + 1, Line );
            details::SetCount( D, Header, Count + 1 );
            D.Index();
            R.m_Lines = { Header + 1, After + 2 };
        }
        else
        {
            if( pR ) return details::Fail( "the file's Light record is empty: take it out of the text first" );
            const record* pG = D.Record( "Group" );
            std::size_t At = pG ? pG->m_Header : D.m_Lines.size();
            if( !pG && !D.m_Lines.empty() && ( D.m_Lines.back().empty() || D.m_Lines.back().back() != '\n' ) ) D.m_Lines.back() += '\n';
            std::vector<std::string> New;
            if( !pG && !D.m_Lines.empty() && doc::isRowLine( D.m_Lines.back() ) ) New.push_back( "\n" );
            New.push_back( "[ Light : 1 ]\n" );
            New.push_back( "{ Name:s  On:s  At:sss  Color:sss  Intensity:s  Radius:s }\n" );
            New.push_back( "  " + Q( Name ) + "  " + Q( On ) + "  " + Q( X ) + " " + Q( Y ) + " " + Q( Z ) + "  \"1\" \"0.85\" \"0.6\"  \"4\"  \"5\"\n" );
            if( pG ) New.push_back( "\n" );
            const std::size_t First = At + ( New[0] == "\n" ? 1 : 0 );
            D.m_Lines.insert( D.m_Lines.begin() + At, New.begin(), New.end() );
            D.Index();
            R.m_Lines = { First + 1, First + 2, First + 3 };
        }
        R.m_bOk = true;
        R.m_Words = "a new light " + std::string(Name) + ( On == "-" ? std::string() : " on " + std::string(On) ) + " at " + std::string(X) + " " + std::string(Y) + " " + std::string(Z) + ": warm white, strength 4, reach 5 m";
        return R;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // DELETE A LIGHT: its line, and the record with it when it was the model's only lamp (a record of none is not written).
    //--------------------------------------------------------------------------------------------------------------------
    inline result DeleteLight( doc& D, std::string_view Name, std::string_view MadeFor = {} )
    {
        result R; if( Stale( D, MadeFor, R ) ) return R;
        const record* pR = D.Record( "Light" );    if( !pR ) return details::Fail( "the model has no light" );
        const row*    pW = D.Row( *pR, Name );     if( !pW ) return details::Fail( "there is no light called " + std::string(Name) );
        const std::size_t Line = pW->m_Line, Header = pR->m_Header;
        if( pR->m_Rows.size() > 1 )
        {
            details::SetCount( D, Header, pR->m_Rows.size() - 1 );
            D.m_Lines.erase( D.m_Lines.begin() + Line );
            R.m_Lines = { Header + 1, Line + 1 };
        }
        else
        {
            std::size_t End = Line + 1;
            if( End < D.m_Lines.size() && doc::Trimmed( D.m_Lines[End] ).empty() ) ++End;        // the empty line that set it apart
            for( std::size_t i = Header; i < End; ++i ) R.m_Lines.push_back( i + 1 );
            D.m_Lines.erase( D.m_Lines.begin() + Header, D.m_Lines.begin() + End );
        }
        D.Index();
        R.m_bOk = true; R.m_Words = "the light " + std::string(Name) + " is gone";
        return R;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // The same text as nodes and wires, for a view. A wire has a role, and a view decides by the role what it shows:
    // a size is not a material, and what a part stands on is not a shape it uses.
    //--------------------------------------------------------------------------------------------------------------------
    enum class node_kind : std::uint8_t { PARAM, VALUE, MATERIAL, PART, MODEL };
    enum class role      : std::uint8_t { FORMULA, STANDS_ON, MATERIAL, OUTPUT, CUTS };      // CUTS: from a part that takes away to a part it is taken out of

    struct node { node_kind m_Kind; std::string m_Name; std::size_t m_Line = 0; std::string m_File = {}; };            // m_Line from 1; 0 for the model. m_File: the part is another parts file (shape use): a node that holds others
    struct wire { std::string m_From; node_kind m_FromKind; std::string m_To; node_kind m_ToKind; role m_Role; std::string m_Port; };

    struct graph
    {
        std::vector<node> m_Nodes;
        std::vector<wire> m_Wires;

        // The inputs nothing leads from: a slider or a formula that no longer does anything. A warning, not a mistake.
        std::vector<std::string> Unused() const
        {
            std::vector<std::string> Out;
            for( auto& N : m_Nodes )
            {
                if( N.m_Kind != node_kind::PARAM && N.m_Kind != node_kind::VALUE ) continue;
                bool b = false; for( auto& W : m_Wires ) if( W.m_From == N.m_Name && W.m_FromKind == N.m_Kind ) { b = true; break; }
                if( !b ) Out.push_back( N.m_Name );
            }
            return Out;
        }
    };

    inline graph Graph( const doc& D )
    {
        graph G; std::map<std::string, node_kind, std::less<>> Inputs; std::set<std::string, std::less<>> Materials;
        auto Names = [&]( const char* pRecord, node_kind K )
        {
            if( auto* pR = D.Record( pRecord ) ) for( auto& W : pR->m_Rows )
            {
                G.m_Nodes.push_back( { K, std::string( D.Value( W, 0 ) ), W.m_Line + 1 } );
                if( K == node_kind::MATERIAL ) Materials.insert( std::string( D.Value( W, 0 ) ) ); else Inputs[ std::string( D.Value( W, 0 ) ) ] = K;
            }
        };
        Names( "Param", node_kind::PARAM ); Names( "Value", node_kind::VALUE ); Names( "Material", node_kind::MATERIAL );

        auto Formula = [&]( std::string_view F, const std::string& To, node_kind ToKind, const std::string& Port )
        {
            std::set<std::string_view> Seen;
            for( auto [b, e] : details::Words( F ) )
            {
                const auto N = F.substr( b, e - b ); auto it = Inputs.find( N );
                if( it == Inputs.end() || !Seen.insert( N ).second ) continue;
                G.m_Wires.push_back( { std::string(N), it->second, To, ToKind, role::FORMULA, Port } );
            }
        };

        if( auto* pR = D.Record( "Value" ) ) if( auto* pC = doc::Column( *pR, "Formula" ) )
            for( auto& W : pR->m_Rows ) Formula( D.Value( W, pC->m_First ), std::string( D.Value( W, 0 ) ), node_kind::VALUE, "Formula" );

        std::vector<std::string> Parts;
        if( auto* pR = D.Record( "Part" ) )
        {
            for( auto& W : pR->m_Rows )
            {
                const std::string P( D.Value( W, 0 ) ); Parts.push_back( P );
                G.m_Nodes.push_back( { node_kind::PART, P, W.m_Line + 1 } );
                for( auto* N : { "Size", "Pos", "Rot" } ) if( auto* pC = doc::Column( *pR, N ) )
                    for( int i = 0; i < pC->m_Count; ++i ) Formula( D.Value( W, pC->m_First + i ), P, node_kind::PART, std::string(N) + "." + "xyz"[ i < 3 ? i : 2 ] );
                if( auto* pC = doc::Column( *pR, "On" ) )
                {
                    // every word of On, by the part of this file it names (a part inside a used file: that used file)
                    const auto On = D.Value( W, pC->m_First ); std::set<std::string_view> Seen;
                    for( auto& Wd : details::PartWords( On ) )
                    {
                        const auto H = On.substr( Wd.m_HeadBegin, Wd.m_HeadEnd - Wd.m_HeadBegin );
                        if( !H.empty() && H != "-" && H != "floor" && Seen.insert( H ).second ) G.m_Wires.push_back( { std::string(H), node_kind::PART, P, node_kind::PART, role::STANDS_ON, "On" } );
                    }
                }
                if( auto* pC = doc::Column( *pR, "Material" ) )
                {
                    const auto M = D.Value( W, pC->m_First );
                    if( Materials.count( M ) ) G.m_Wires.push_back( { std::string(M), node_kind::MATERIAL, P, node_kind::PART, role::MATERIAL, "Material" } );
                }
            }
        }
        // A part that takes away (Arg cuts) is no part of the model: its wire goes to each part it is taken out of, and that part's
        // wire goes on into the model. What is drawn is what leads into the model.
        std::set<std::string, std::less<>> Cutters;
        if( auto* pR = D.Record( "Arg" ) ) if( auto* pC = doc::Column( *pR, "Value" ) )
            for( auto& W : pR->m_Rows )
            {
                if( details::isFile( D, W ) ) { for( auto& N : G.m_Nodes ) if( N.m_Kind == node_kind::PART && N.m_Name == D.Value( W, 0 ) ) N.m_File = std::string( D.Value( W, pC->m_First ) ); continue; }
                if( !details::isCuts( D, W ) ) { Formula( D.Value( W, pC->m_First ), std::string( D.Value( W, 0 ) ), node_kind::PART, "Arg." + std::string( D.Value( W, 1 ) ) ); continue; }
                const std::string Cutter( D.Value( W, 0 ) ); const std::string_view V = D.Value( W, pC->m_First ); Cutters.insert( Cutter ); std::set<std::string> Seen;
                for( auto& Wd : details::PartWords( V ) )
                {
                    const std::string To( V.substr( Wd.m_HeadBegin, Wd.m_HeadEnd - Wd.m_HeadBegin ) );
                    for( auto& P : Parts ) if( P == To && Seen.insert( To ).second ) { G.m_Wires.push_back( { Cutter, node_kind::PART, To, node_kind::PART, role::CUTS, "cuts" } ); break; }
                }
            }

        G.m_Nodes.push_back( { node_kind::MODEL, "model", 0 } );
        for( auto& P : Parts ) if( !Cutters.count( P ) ) G.m_Wires.push_back( { P, node_kind::PART, "model", node_kind::MODEL, role::OUTPUT, "part" } );
        return G;
    }

    //--------------------------------------------------------------------------------------------------------------------
    // WHY: what one value of a part comes from, down to the sliders. "Why is the shelf this deep?"
    //   shelf.Size[2] is "2*lz + leg"; lz is "depth/2 - inset - leg/2"; so the sliders are depth, inset and leg.
    //--------------------------------------------------------------------------------------------------------------------
    struct why
    {
        bool                                              m_bOk = false;
        std::string                                       m_Formula;                // as it stands in the part's line
        std::size_t                                       m_Line = 0;
        std::vector<std::pair<std::string, std::string>>  m_Values;                 // the formulas on the way: name, formula
        std::vector<std::string>                          m_Sliders;                // the sliders it ends at, each once
    };

    inline why Why( const doc& D, std::string_view Part, std::string_view Column, int Index )
    {
        why Out;
        const record* pR = D.Record( "Part" ); if( !pR ) return Out;
        const row*    pW = D.Row( *pR, Part ); if( !pW ) return Out;
        const column* pC = doc::Column( *pR, Column ); if( !pC || Index < 0 || Index >= pC->m_Count ) return Out;
        Out.m_bOk = true; Out.m_Formula = std::string( D.Value( *pW, pC->m_First + Index ) ); Out.m_Line = pW->m_Line + 1;
        const record* pV = D.Record( "Value" ); const record* pP = D.Record( "Param" );
        const column* pF = pV ? doc::Column( *pV, "Formula" ) : nullptr;
        std::set<std::string> Seen; std::vector<std::string> Open{ Out.m_Formula };
        while( !Open.empty() )
        {
            const std::string F = std::move( Open.back() ); Open.pop_back();
            for( auto [b, e] : details::Words( F ) )
            {
                const std::string N = F.substr( b, e - b );
                if( !Seen.insert( N ).second ) continue;
                if( pP && D.Row( *pP, N ) ) { Out.m_Sliders.push_back( N ); continue; }
                if( pV && pF ) if( auto* pRow = D.Row( *pV, N ) )
                {
                    Out.m_Values.push_back( { N, std::string( D.Value( *pRow, pF->m_First ) ) } );
                    Open.push_back( Out.m_Values.back().second );
                }
            }
        }
        return Out;
    }
}
#endif
